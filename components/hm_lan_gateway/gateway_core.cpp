#include "gateway_core.h"

#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifdef ESP_PLATFORM
#include <lwip/sockets.h>
#define SOCK(name) lwip_##name
#else
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>
#define SOCK(name) ::name
#endif

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

namespace hmgw {

// Serial protocol of the radio module, destination "system"
static constexpr uint8_t DEST_SYSTEM = 0x00;
static constexpr uint8_t DEST_BIDCOS = 0x01;
static constexpr uint8_t DEST_COMMON = 0xFE;
static constexpr uint8_t BIDCOS_SET_ADDRESS = 0x00;
static constexpr uint8_t BIDCOS_ACK = 0x04;
static constexpr uint8_t CMD_IDENTIFY = 0x00;
static constexpr uint8_t CMD_GET_VERSION = 0x02;
static constexpr uint8_t CMD_CHANGE_APP = 0x03;
static constexpr uint8_t CMD_ACK = 0x04;
static constexpr uint8_t CMD_UPDATE_FIRMWARE = 0x05;
static constexpr uint8_t CMD_GET_SERIAL = 0x0B;
static constexpr uint8_t ACK_OK = 0x01;
static constexpr uint8_t ACK_OK_DATA = 0x02;

static constexpr const char *TAG_BOOTLOADER = "Co_CPU_BL";
static constexpr const char *TAG_APP = "Co_CPU_App";
static constexpr const char *TAG_DUAL = "DualCoPro_App";

static constexpr uint32_t RESET_HOLD_MS = 20;
static constexpr uint32_t BOOT_WAIT_MS = 1000;
static constexpr uint32_t ANSWER_MS = 1000;
static constexpr uint32_t APP_START_MS = 3000;
static constexpr uint32_t FLASH_ACK_MS = 4000;
static constexpr uint32_t PROBE_AGAIN_MS = 15000;
static constexpr uint8_t MAX_RETRIES = 3;
// The CCU sends a keepalive about every second. hmlangw gives up after 20 s as well.
static constexpr uint32_t KEEPALIVE_TIMEOUT_MS = 20000;
// A client that never finishes the handshake must not block the port
static constexpr uint32_t HANDSHAKE_TIMEOUT_MS = 10000;
static constexpr size_t MAX_PENDING_OUT = 8192;

uint16_t crc16(const uint8_t *data, size_t len) {
  uint16_t crc = 0xD77F;
  while (len--) {
    crc ^= (uint16_t) (*data++) << 8;
    for (int i = 0; i < 8; i++)
      crc = (crc & 0x8000) ? (uint16_t) ((crc << 1) ^ 0x8005) : (uint16_t) (crc << 1);
  }
  return crc;
}

std::vector<uint8_t> build_frame(uint8_t dest, uint8_t counter, const uint8_t *payload, size_t len) {
  std::vector<uint8_t> plain;
  plain.reserve(len + 7);
  const uint16_t frame_len = len + 2;  // destination + counter + payload
  plain.push_back(0xFD);
  plain.push_back(frame_len >> 8);
  plain.push_back(frame_len & 0xFF);
  plain.push_back(dest);
  plain.push_back(counter);
  plain.insert(plain.end(), payload, payload + len);
  const uint16_t crc = crc16(plain.data(), plain.size());
  plain.push_back(crc >> 8);
  plain.push_back(crc & 0xFF);

  std::vector<uint8_t> out;
  out.reserve(plain.size() + 8);
  out.push_back(0xFD);
  for (size_t i = 1; i < plain.size(); i++) {
    if (plain[i] == 0xFC || plain[i] == 0xFD) {
      out.push_back(0xFC);
      out.push_back(plain[i] & 0x7F);
    } else {
      out.push_back(plain[i]);
    }
  }
  return out;
}

void FrameParser::reset() {
  this->raw_.clear();
  this->data_.clear();
  this->escape_ = false;
  this->done_ = false;
}

bool FrameParser::feed(uint8_t byte) {
  if (byte == 0xFD) {  // never occurs inside a frame, so this always is a start
    this->reset();
    this->raw_.push_back(byte);
    this->data_.push_back(byte);
    return false;
  }
  if (this->data_.empty() || this->done_)
    return false;  // noise between frames
  this->raw_.push_back(byte);
  if (byte == 0xFC && !this->escape_) {
    this->escape_ = true;
    return false;
  }
  this->data_.push_back(this->escape_ ? (uint8_t) (byte | 0x80) : byte);
  this->escape_ = false;

  if (this->data_.size() < 3)
    return false;
  const size_t total = (((size_t) this->data_[1] << 8) | this->data_[2]) + 5;
  if (total > MAX_FRAME || total < 8) {
    this->reset();
    return false;
  }
  this->done_ = this->data_.size() >= total;
  return this->done_;
}

bool FrameParser::crc_ok() const {
  const size_t n = this->data_.size();
  if (n < 8)
    return false;
  return crc16(this->data_.data(), n - 2) == (uint16_t) ((this->data_[n - 2] << 8) | this->data_[n - 1]);
}

// ---------------------------------------------------------------------------------------------------------------------

GatewayCore::~GatewayCore() { this->close_all_(); }

void GatewayCore::logf_(LogLevel level, const char *fmt, ...) {
  char text[192];
  va_list args;
  va_start(args, fmt);
  vsnprintf(text, sizeof(text), fmt, args);
  va_end(args);
  this->platform_->log(level, text);
}

void GatewayCore::set_status_(const char *fmt, ...) {
  char text[128];
  va_list args;
  va_start(args, fmt);
  vsnprintf(text, sizeof(text), fmt, args);
  va_end(args);
  this->status_ = text;
}

void GatewayCore::start() {
  this->address_ = this->platform_->load_address();
  this->probed_ = false;
  this->retries_ = 0;
  this->set_status_("Suche Funkmodul");
  this->begin_reset_(State::IDENTIFY);
}

void GatewayCore::stop() {
  this->close_all_();
  this->platform_->set_reset(true);  // a module nobody listens to must not answer devices
}

void GatewayCore::request_reset() {
  if (this->state_ == State::FLASH_BOOT || this->state_ == State::FLASH_WRITE ||
      (this->state_ == State::RESET_HOLD && this->after_reset_ == State::FLASH_BOOT))
    return;
  this->logf_(LogLevel::INFO, "Reset requested");
  this->close_(this->data_);
  this->close_(this->keepalive_);
  this->start();
}

void GatewayCore::enter_(State state, uint32_t timeout_ms) {
  this->state_ = state;
  this->state_since_ = this->platform_->now_ms();
  this->state_timeout_ = timeout_ms;
}

bool GatewayCore::timed_out_() const {
  return this->platform_->now_ms() - this->state_since_ >= this->state_timeout_;
}

void GatewayCore::begin_reset_(State after) {
  this->after_reset_ = after;
  this->platform_->set_reset(true);
  this->parser_.reset();
  this->enter_(State::RESET_HOLD, RESET_HOLD_MS);
}

void GatewayCore::send_system_(uint8_t command, const uint8_t *data, size_t len) {
  std::vector<uint8_t> payload;
  payload.reserve(len + 1);
  payload.push_back(command);
  if (len)
    payload.insert(payload.end(), data, data + len);
  const auto frame = build_frame(DEST_SYSTEM, this->counter_++, payload.data(), payload.size());
  this->platform_->uart_write(frame.data(), frame.size());
}

void GatewayCore::step_failed_(const char *what) {
  if (++this->retries_ < MAX_RETRIES) {
    this->logf_(LogLevel::WARN, "Radio module: no answer (%s), trying again", what);
    this->begin_reset_(State::IDENTIFY);
    return;
  }
  this->logf_(LogLevel::ERROR, "Radio module: no answer (%s). Check wiring (TX/RX crossed?), 3.3 V and reset pin", what);
  this->set_status_("Funkmodul antwortet nicht");
  this->enter_(State::FAILED, PROBE_AGAIN_MS);
}

void GatewayCore::on_tag_(const std::string &tag) {
  if (this->state_ == State::FLASH_BOOT) {
    if (tag == TAG_BOOTLOADER) {
      this->flash_pos_ = 0;
      this->flash_block_ = 0;
      this->enter_(State::FLASH_WRITE, FLASH_ACK_MS);
      this->flash_next_block_();
    }
    return;
  }
  if (this->state_ != State::BOOTING && this->state_ != State::IDENTIFY && this->state_ != State::START_APP)
    return;
  if (this->probed_) {  // reset between two connections: the CCU starts the application itself
    this->enter_(State::READY, 0);
    return;
  }
  if (tag == TAG_BOOTLOADER) {
    if (this->state_ != State::START_APP) {
      this->enter_(State::START_APP, APP_START_MS);
      this->send_system_(CMD_CHANGE_APP);
    }
  } else if (tag == TAG_APP) {
    this->enter_(State::GET_VERSION, ANSWER_MS);
    this->send_system_(CMD_GET_VERSION);
  } else {
    this->logf_(LogLevel::ERROR,
                "Radio module runs %s. A LAN gateway needs the HomeMatic-only firmware 1.4.1, please flash it", tag.c_str());
    this->set_status_("Falsche Modul-Firmware (%s), 1.4.1 noetig", tag.c_str());
    this->version_ = tag;
    this->enter_(State::WRONG_FIRMWARE, 0);
  }
}

void GatewayCore::on_frame_() {
  const auto &f = this->parser_.data();
  if (!this->parser_.crc_ok()) {
    this->logf_(LogLevel::WARN, "Radio module: checksum error, frame dropped");
    return;
  }
  this->frames_rx_++;
  if (this->state_ == State::READY)
    return;  // read_uart_() passes it on

  const uint8_t dest = f[3], command = f[5];
  const uint8_t *data = f.data() + 6;
  const size_t len = f.size() - 8;

  // "I am ..." comes unasked after a start and as the answer to IDENTIFY
  const std::string text(reinterpret_cast<const char *>(data), len);
  if (dest == DEST_SYSTEM || dest == DEST_COMMON) {
    for (const char *tag : {TAG_BOOTLOADER, TAG_APP, TAG_DUAL}) {
      if (text.find(tag) != std::string::npos) {
        this->on_tag_(tag);
        return;
      }
    }
  }
  if (dest != DEST_SYSTEM || command != CMD_ACK || len < 1)
    return;

  switch (this->state_) {
    case State::GET_VERSION:
      if (data[0] == ACK_OK_DATA && len >= 7) {
        char version[16];
        snprintf(version, sizeof(version), "%u.%u.%u", data[4], data[5], data[6]);
        this->version_ = version;
        this->enter_(State::GET_SERIAL, ANSWER_MS);
        this->send_system_(CMD_GET_SERIAL);
      }
      break;
    case State::GET_SERIAL:
      if (data[0] == ACK_OK_DATA && len >= 11) {
        this->serial_.assign(reinterpret_cast<const char *>(data + 1), 10);
        this->probed_ = true;
        this->retries_ = 0;
        this->logf_(LogLevel::INFO, "Radio module OK: serial %s, firmware %s", this->serial_.c_str(),
                    this->version_.c_str());
        this->set_status_("Bereit, warte auf OpenCCU");
        this->begin_reset_(State::IDENTIFY);  // hand over a freshly started module
      }
      break;
    case State::FLASH_WRITE:
      if (data[0] == ACK_OK) {
        this->flash_next_block_();
      } else {
        this->flash_failed_("Block abgelehnt");
      }
      break;
    default:
      break;
  }
}

void GatewayCore::read_uart_() {
  uint8_t buf[128];
  size_t budget = 2048;  // keep the loop short
  while (budget > 0) {
    size_t n = this->platform_->uart_available();
    if (n == 0)
      return;
    if (n > sizeof(buf))
      n = sizeof(buf);
    if (!this->platform_->uart_read(buf, n))
      return;
    budget = budget > n ? budget - n : 0;
    if (this->state_ == State::RESET_HOLD)
      continue;
    for (size_t i = 0; i < n; i++) {
      if (!this->parser_.feed(buf[i]))
        continue;
      const bool pass_on = this->state_ == State::READY && this->synced_ && this->data_.fd >= 0;
      this->on_frame_();
      if (!pass_on || !this->parser_.crc_ok())
        continue;
      if (this->is_own_answer_()) {
        this->own_request_ = false;
        continue;
      }
      const auto &f = this->parser_.data();
      if (f[3] == DEST_SYSTEM && f[5] == CMD_IDENTIFY &&
          std::string(f.begin() + 6, f.end() - 2).find(TAG_APP) != std::string::npos)
        this->restore_address_();
      this->send_(this->data_, this->parser_.raw().data(), this->parser_.raw().size());
    }
  }
}

// The CCU sets its radio address only once after its own start, not again when it reconnects to a gateway. The module is
// restarted between two sessions, so remember the address and set it whenever the module's application has started.
void GatewayCore::watch_ccu_(const uint8_t *data, size_t len) {
  for (size_t i = 0; i < len; i++) {
    if (!this->ccu_parser_.feed(data[i]) || !this->ccu_parser_.crc_ok())
      continue;
    const auto &f = this->ccu_parser_.data();
    if (f.size() != 11 || f[3] != DEST_BIDCOS || f[5] != BIDCOS_SET_ADDRESS)
      continue;
    const uint32_t address = ((uint32_t) f[6] << 16) | ((uint32_t) f[7] << 8) | f[8];
    if (address == 0 || address == this->address_)
      continue;
    this->address_ = address;
    this->platform_->save_address(address);
    this->logf_(LogLevel::INFO, "CCU radio address is %06X", (unsigned) address);
  }
}

void GatewayCore::restore_address_() {
  if (this->address_ == 0)
    return;
  const uint8_t payload[4] = {BIDCOS_SET_ADDRESS, (uint8_t) (this->address_ >> 16), (uint8_t) (this->address_ >> 8),
                              (uint8_t) this->address_};
  this->own_counter_ = 0xF0;
  this->own_request_ = true;
  this->own_since_ = this->platform_->now_ms();
  const auto frame = build_frame(DEST_BIDCOS, this->own_counter_, payload, sizeof(payload));
  this->platform_->uart_write(frame.data(), frame.size());
  this->logf_(LogLevel::DEBUG, "CCU radio address %06X restored", (unsigned) this->address_);
}

bool GatewayCore::is_own_answer_() const {
  const auto &f = this->parser_.data();
  return this->own_request_ && this->platform_->now_ms() - this->own_since_ < 1000 && f[3] == DEST_BIDCOS &&
         f[4] == this->own_counter_ && f[5] == BIDCOS_ACK;
}

void GatewayCore::module_tick_() {
  this->read_uart_();
  if (this->state_ == State::READY || this->state_ == State::WRONG_FIRMWARE || !this->timed_out_())
    return;
  switch (this->state_) {
    case State::RESET_HOLD:
      this->platform_->set_reset(false);
      if (this->after_reset_ == State::FLASH_BOOT) {
        this->enter_(State::FLASH_BOOT, FLASH_ACK_MS);
      } else {
        this->enter_(State::BOOTING, BOOT_WAIT_MS);
      }
      break;
    case State::BOOTING:  // banner missed: ask
      this->enter_(State::IDENTIFY, ANSWER_MS);
      this->send_system_(CMD_IDENTIFY);
      break;
    case State::IDENTIFY:
      this->probed_ = false;
      this->step_failed_("identify");
      break;
    case State::START_APP:
      this->step_failed_("application start");
      break;
    case State::GET_VERSION:
      this->step_failed_("version");
      break;
    case State::GET_SERIAL:
      this->step_failed_("serial number");
      break;
    case State::FAILED:
      this->retries_ = 0;
      this->begin_reset_(State::IDENTIFY);
      break;
    case State::FLASH_BOOT:
      this->flash_failed_("Bootloader nicht erreicht");
      break;
    case State::FLASH_WRITE:
      this->flash_failed_("keine Antwort");
      break;
    default:
      break;
  }
}

// --- flashing the radio module ---------------------------------------------------------------------------------------

bool GatewayCore::request_flash() {
  if (this->firmware_ == nullptr || this->firmware_len_ < 4) {
    this->logf_(LogLevel::ERROR, "No module firmware in this build (option module_firmware)");
    return false;
  }
  if (this->state_ == State::FLASH_BOOT || this->state_ == State::FLASH_WRITE ||
      (this->state_ == State::RESET_HOLD && this->after_reset_ == State::FLASH_BOOT))
    return false;
  // Check the whole image before the first byte goes out
  for (size_t pos = 0; pos < this->firmware_len_;) {
    const size_t left = this->firmware_len_ - pos;
    const size_t len = left < 2 ? 0 : ((size_t) this->firmware_[pos] << 8) | this->firmware_[pos + 1];
    if (len < 3 || len > 2048 || len > left - 2) {
      this->logf_(LogLevel::ERROR, "Module firmware image is damaged, not flashing");
      return false;
    }
    pos += 2 + len;
  }
  this->close_(this->data_);
  this->close_(this->keepalive_);
  this->probed_ = false;
  this->retries_ = 0;
  this->logf_(LogLevel::WARN, "Flashing the radio module, do not switch off");
  this->set_status_("Flashe Funkmodul");
  this->begin_reset_(State::FLASH_BOOT);
  return true;
}

void GatewayCore::flash_next_block_() {
  if (this->flash_pos_ >= this->firmware_len_) {
    this->logf_(LogLevel::INFO, "Module firmware written (%u blocks)", (unsigned) this->flash_block_);
    this->set_status_("Flashen fertig, pruefe Modul");
    this->begin_reset_(State::IDENTIFY);
    return;
  }
  const size_t len = ((size_t) this->firmware_[this->flash_pos_] << 8) | this->firmware_[this->flash_pos_ + 1];
  // The last two bytes of a block are the file's own checksum, the module does not get them
  this->send_system_(CMD_UPDATE_FIRMWARE, this->firmware_ + this->flash_pos_ + 2, len - 2);
  this->flash_pos_ += 2 + len;
  this->flash_block_++;
  this->set_status_("Flashe Funkmodul: %u %%", (unsigned) (this->flash_pos_ * 100 / this->firmware_len_));
  this->enter_(State::FLASH_WRITE, FLASH_ACK_MS);
}

void GatewayCore::flash_failed_(const char *why) {
  this->logf_(LogLevel::ERROR, "Flashing failed at block %u: %s. The bootloader is untouched, try again",
              (unsigned) this->flash_block_, why);
  this->set_status_("Flashen fehlgeschlagen: %s", why);
  this->retries_ = 0;
  this->enter_(State::FAILED, PROBE_AGAIN_MS);
}

// --- network ---------------------------------------------------------------------------------------------------------

static void set_nonblocking(int fd) {
  const int flags = SOCK(fcntl)(fd, F_GETFL, 0);
  SOCK(fcntl)(fd, F_SETFL, flags | O_NONBLOCK);
}

int GatewayCore::listen_(uint16_t port) {
  const int fd = SOCK(socket)(AF_INET, SOCK_STREAM, 0);
  if (fd < 0)
    return -1;
  int yes = 1;
  SOCK(setsockopt)(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
  struct sockaddr_in addr;
  memset(&addr, 0, sizeof(addr));
  addr.sin_family = AF_INET;
  addr.sin_port = htons(port);
  addr.sin_addr.s_addr = htonl(INADDR_ANY);
  if (SOCK(bind)(fd, (struct sockaddr *) &addr, sizeof(addr)) != 0 || SOCK(listen)(fd, 2) != 0) {
    SOCK(close)(fd);
    return -1;
  }
  set_nonblocking(fd);
  return fd;
}

void GatewayCore::close_(Client &client) {
  if (client.fd >= 0)
    SOCK(close)(client.fd);
  client = Client();
  if (&client == &this->data_)
    this->synced_ = false;
}

void GatewayCore::close_all_() {
  this->close_(this->data_);
  this->close_(this->keepalive_);
  for (int *fd : {&this->listen_data_, &this->listen_keepalive_}) {
    if (*fd >= 0)
      SOCK(close)(*fd);
    *fd = -1;
  }
}

void GatewayCore::drop_data_client_(const char *why) {
  if (this->data_.fd < 0)
    return;
  this->logf_(LogLevel::INFO, "CCU disconnected (%s)", why);
  this->close_(this->data_);
  if (this->state_ == State::READY) {
    this->set_status_("Bereit, warte auf OpenCCU");
    this->begin_reset_(State::IDENTIFY);  // forget the old session, stop answering devices
  }
}

bool GatewayCore::flush_(Client &client) {
  while (!client.out.empty()) {
    const int n = SOCK(send)(client.fd, client.out.data(), client.out.size(), MSG_NOSIGNAL);
    if (n > 0) {
      client.out.erase(client.out.begin(), client.out.begin() + n);
    } else {
      return n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK);
    }
  }
  return true;
}

void GatewayCore::send_(Client &client, const uint8_t *data, size_t len) {
  if (client.fd < 0)
    return;
  client.out.insert(client.out.end(), data, data + len);
  const bool alive = this->flush_(client);
  if (alive && client.out.size() <= MAX_PENDING_OUT)
    return;
  if (&client == &this->data_) {
    this->drop_data_client_(alive ? "send buffer full" : "send error");
  } else {
    this->close_(client);
  }
}

void GatewayCore::accept_(int listen_fd, Client &client, bool is_data) {
  if (listen_fd < 0)
    return;
  struct sockaddr_in addr;
  socklen_t addr_len = sizeof(addr);
  const int fd = SOCK(accept)(listen_fd, (struct sockaddr *) &addr, &addr_len);
  if (fd < 0)
    return;
  const uint32_t ip = ntohl(addr.sin_addr.s_addr);
  this->logf_(LogLevel::INFO, "%u.%u.%u.%u connected to %s port", (unsigned) (ip >> 24), (unsigned) (ip >> 16) & 0xFF,
              (unsigned) (ip >> 8) & 0xFF, (unsigned) ip & 0xFF, is_data ? "data" : "keepalive");

  // A new connection wins: after a WLAN drop the old one looks alive for minutes, and the CCU would be locked out
  if (is_data) {
    this->drop_data_client_("replaced by a new connection");
    this->close_(this->keepalive_);  // belongs to the old session, its timeout must not end the new one
  } else {
    this->close_(client);
  }
  set_nonblocking(fd);
  int yes = 1;
  SOCK(setsockopt)(fd, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof(yes));
  SOCK(setsockopt)(fd, SOL_SOCKET, SO_KEEPALIVE, &yes, sizeof(yes));
  int idle = 30, interval = 5, count = 3;
  SOCK(setsockopt)(fd, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof(idle));
  SOCK(setsockopt)(fd, IPPROTO_TCP, TCP_KEEPINTVL, &interval, sizeof(interval));
  SOCK(setsockopt)(fd, IPPROTO_TCP, TCP_KEEPCNT, &count, sizeof(count));
  client.fd = fd;
  client.last_rx = this->platform_->now_ms();
}

void GatewayCore::greet_(Client &client, bool is_data) {
  char text[128];
  const int n = snprintf(text, sizeof(text), "H01,01,Revilo-HM-LGW,1.1.1,%s\r\nS02,%s\r\n", this->serial_.c_str(),
                         is_data ? "BidCoS-over-LAN-1.0" : "SysCom-1.0");
  client.greeted = true;
  client.last_rx = this->platform_->now_ms();
  this->send_(client, reinterpret_cast<const uint8_t *>(text), n);
}

void GatewayCore::read_data_client_() {
  uint8_t buf[512];
  for (int round = 0; round < 4 && this->data_.fd >= 0; round++) {
    const int n = SOCK(recv)(this->data_.fd, buf, sizeof(buf), 0);
    if (n == 0) {
      this->drop_data_client_("closed by CCU");
      return;
    }
    if (n < 0) {
      if (errno != EAGAIN && errno != EWOULDBLOCK)
        this->drop_data_client_("connection lost");
      return;
    }
    this->data_.last_rx = this->platform_->now_ms();
    size_t pos = 0;
    while (!this->synced_ && pos < (size_t) n) {  // the answer to our "S02," ends the text part
      const char c = (char) buf[pos++];
      if (c != '\n') {
        if (c != '\r')
          this->data_.line.push_back(c);
        if (this->data_.line.size() > 200) {
          this->drop_data_client_("not a CCU");
          return;
        }
        continue;
      }
      unsigned index = 0, result = 0;
      if (sscanf(this->data_.line.c_str(), ">%x,%u", &index, &result) == 2 && index == 2 && result == 0) {
        this->synced_ = true;
        this->parser_.reset();
        this->ccu_parser_.reset();
        this->own_request_ = false;
        this->logf_(LogLevel::INFO, "CCU session established");
        this->set_status_("Mit OpenCCU verbunden");
      }
      this->data_.line.clear();
    }
    if (this->synced_ && pos < (size_t) n) {
      this->watch_ccu_(buf + pos, n - pos);
      this->platform_->uart_write(buf + pos, n - pos);
    }
  }
}

void GatewayCore::read_keepalive_client_() {
  uint8_t buf[128];
  const int n = SOCK(recv)(this->keepalive_.fd, buf, sizeof(buf), 0);
  if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
    this->close_(this->keepalive_);
    return;
  }
  for (int i = 0; i < n; i++) {
    this->keepalive_.last_rx = this->platform_->now_ms();
    const char c = (char) buf[i];
    if (c != '\n') {
      if (c != '\r' && this->keepalive_.line.size() < 100)
        this->keepalive_.line.push_back(c);
      continue;
    }
    // "K05" -> ">K05", "L06,02,00FF,00" (LED) -> ">L06". The CCU compares the text, so echo its own digits.
    const std::string line = this->keepalive_.line;
    this->keepalive_.line.clear();
    if (line.size() >= 3 && (line[0] == 'K' || line[0] == 'L')) {
      const std::string answer = ">" + line.substr(0, 3) + "\r\n";
      this->send_(this->keepalive_, reinterpret_cast<const uint8_t *>(answer.data()), answer.size());
      if (this->keepalive_.fd < 0)
        return;
    }
  }
}

void GatewayCore::network_tick_(bool network_up) {
  const uint32_t now = this->platform_->now_ms();
  const bool serve = network_up && this->probed_;
  if (!serve) {
    if (this->listen_data_ >= 0 || this->listen_keepalive_ >= 0) {
      const bool had_client = this->data_.fd >= 0;
      this->close_all_();
      if (this->state_ == State::READY) {
        this->set_status_("Netzwerk getrennt");
        if (had_client)
          this->begin_reset_(State::IDENTIFY);
      }
    }
    return;
  }
  if (this->listen_data_ < 0 || this->listen_keepalive_ < 0) {
    if (this->listen_failed_ && now - this->listen_retry_ < 5000)
      return;
    this->close_all_();
    this->listen_data_ = this->listen_(this->data_port_);
    this->listen_keepalive_ = this->listen_(this->keepalive_port_);
    this->listen_failed_ = this->listen_data_ < 0 || this->listen_keepalive_ < 0;
    this->listen_retry_ = now;
    if (this->listen_failed_) {
      this->logf_(LogLevel::ERROR, "Cannot open ports %u/%u (errno %d)", this->data_port_, this->keepalive_port_, errno);
      return;
    }
    this->set_status_("Bereit, warte auf OpenCCU");
    this->logf_(LogLevel::INFO, "Listening on ports %u and %u", this->data_port_, this->keepalive_port_);
  }

  this->accept_(this->listen_data_, this->data_, true);
  this->accept_(this->listen_keepalive_, this->keepalive_, false);

  // The CCU talks to the module right after the greeting, so greet only when it has started
  if (this->data_.fd >= 0 && !this->data_.greeted && this->state_ == State::READY)
    this->greet_(this->data_, true);
  if (this->keepalive_.fd >= 0 && !this->keepalive_.greeted)
    this->greet_(this->keepalive_, false);

  if (this->data_.fd >= 0 && this->data_.greeted)
    this->read_data_client_();
  if (this->keepalive_.fd >= 0)
    this->read_keepalive_client_();

  if (this->data_.fd >= 0 && !this->flush_(this->data_))
    this->drop_data_client_("send error");
  if (this->keepalive_.fd >= 0 && !this->flush_(this->keepalive_))
    this->close_(this->keepalive_);

  if (this->data_.fd >= 0 && !this->synced_ && now - this->data_.last_rx > HANDSHAKE_TIMEOUT_MS &&
      (int32_t) (now - this->data_.last_rx) > 0)
    this->drop_data_client_("handshake timeout");
  if (this->keepalive_.fd >= 0 && (int32_t) (now - this->keepalive_.last_rx) > (int32_t) KEEPALIVE_TIMEOUT_MS) {
    this->logf_(LogLevel::WARN, "No keepalive from the CCU for 20 s");
    this->close_(this->keepalive_);
    this->drop_data_client_("keepalive timeout");
  }
}

void GatewayCore::loop(bool network_up) {
  this->module_tick_();
  this->network_tick_(network_up);
}

}  // namespace hmgw
