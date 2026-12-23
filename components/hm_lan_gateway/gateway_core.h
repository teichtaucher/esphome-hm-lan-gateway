// HomeMatic (BidCos-RF) LAN gateway for the HM-MOD-RPI-PCB radio module.
//
// Platform independent core: no ESPHome includes, so the same code runs on the ESP32 and in the PC tests.
// Protocol modelled on hmlangw (MIT, (c) 2015-2023 Oliver Kastl, Jens Maus, Jerome Pech). See LICENSE.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace hmgw {

enum class LogLevel { ERROR, WARN, INFO, DEBUG };

/// What the core needs from the board.
class Platform {
 public:
  virtual ~Platform() = default;
  virtual size_t uart_available() = 0;
  virtual bool uart_read(uint8_t *data, size_t len) = 0;
  virtual void uart_write(const uint8_t *data, size_t len) = 0;
  /// true = hold the radio module in reset
  virtual void set_reset(bool hold) = 0;
  virtual uint32_t now_ms() = 0;
  virtual void log(LogLevel level, const char *text) = 0;
  /// BidCoS address of the CCU (24 bit), 0 = none. Must survive a power cut.
  virtual uint32_t load_address() = 0;
  virtual void save_address(uint32_t address) = 0;
};

uint16_t crc16(const uint8_t *data, size_t len);
/// Build a serial frame (escaped, with CRC). payload = command byte + data.
std::vector<uint8_t> build_frame(uint8_t dest, uint8_t counter, const uint8_t *payload, size_t len);

/// Cuts the module's byte stream into frames.
class FrameParser {
 public:
  /// Feed one byte. Returns true when raw()/data() hold a complete frame.
  bool feed(uint8_t byte);
  void reset();
  /// The frame as it came over the wire, still escaped
  const std::vector<uint8_t> &raw() const { return this->raw_; }
  /// Unescaped: FD len len dest counter command data... crc crc
  const std::vector<uint8_t> &data() const { return this->data_; }
  bool crc_ok() const;

 protected:
  static constexpr size_t MAX_FRAME = 2300;
  std::vector<uint8_t> raw_;
  std::vector<uint8_t> data_;
  bool escape_{false};
  bool done_{false};
};

enum class State : uint8_t {
  RESET_HOLD,   // reset line pulled
  BOOTING,      // wait for the boot banner
  IDENTIFY,     // ask bootloader or application
  START_APP,    // bootloader found, application starting
  GET_VERSION,
  GET_SERIAL,
  READY,        // module known, waiting for or serving the CCU
  WRONG_FIRMWARE,  // DualCoPro firmware
  FAILED,       // no answer, tried again later
  FLASH_BOOT,   // bring the module into the bootloader for flashing
  FLASH_WRITE,
};

class GatewayCore {
 public:
  explicit GatewayCore(Platform *platform) : platform_(platform) {}
  ~GatewayCore();

  void set_ports(uint16_t data_port, uint16_t keepalive_port) {
    this->data_port_ = data_port;
    this->keepalive_port_ = keepalive_port;
  }
  /// Module firmware image: repeated [len hi, len lo, len bytes]. Memory stays with the caller.
  void set_firmware(const uint8_t *image, size_t len) {
    this->firmware_ = image;
    this->firmware_len_ = len;
  }

  void start();
  void loop(bool network_up);
  void stop();

  void request_reset();
  /// Returns false when flashing is not possible right now.
  bool request_flash();

  State state() const { return this->state_; }
  bool module_ok() const { return this->state_ == State::READY; }
  bool ccu_connected() const { return this->data_.fd >= 0 && this->synced_; }
  const std::string &serial() const { return this->serial_; }
  const std::string &firmware_version() const { return this->version_; }
  const std::string &status() const { return this->status_; }
  uint32_t frames_received() const { return this->frames_rx_; }

 protected:
  struct Client {
    int fd{-1};
    uint32_t last_rx{0};
    std::string line;          // text received so far, until the line is complete
    std::vector<uint8_t> out;  // not yet accepted by the TCP stack
    bool greeted{false};
  };

  void logf_(LogLevel level, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
  void set_status_(const char *fmt, ...) __attribute__((format(printf, 2, 3)));

  // module
  void enter_(State state, uint32_t timeout_ms);
  bool timed_out_() const;
  void begin_reset_(State after);
  void module_tick_();
  void read_uart_();
  void on_frame_();
  void on_tag_(const std::string &tag);
  void send_system_(uint8_t command, const uint8_t *data = nullptr, size_t len = 0);
  void step_failed_(const char *what);
  void watch_ccu_(const uint8_t *data, size_t len);
  void restore_address_();
  bool is_own_answer_() const;
  void flash_next_block_();
  void flash_failed_(const char *why);

  // network
  int listen_(uint16_t port);
  void network_tick_(bool network_up);
  void accept_(int listen_fd, Client &client, bool is_data);
  void greet_(Client &client, bool is_data);
  void read_data_client_();
  void read_keepalive_client_();
  void send_(Client &client, const uint8_t *data, size_t len);
  bool flush_(Client &client);
  void close_(Client &client);
  void drop_data_client_(const char *why);
  void close_all_();

  Platform *platform_;
  uint16_t data_port_{2000};
  uint16_t keepalive_port_{2001};

  State state_{State::FAILED};
  State after_reset_{State::IDENTIFY};
  uint32_t state_since_{0};
  uint32_t state_timeout_{0};
  uint8_t retries_{0};
  uint8_t counter_{0};
  bool probed_{false};  // version and serial are known
  FrameParser parser_;      // from the module
  FrameParser ccu_parser_;  // from the CCU, only listened to
  uint32_t address_{0};     // the CCU's radio address
  bool own_request_{false};
  uint8_t own_counter_{0};
  uint32_t own_since_{0};
  std::string serial_;
  std::string version_;
  std::string status_;
  uint32_t frames_rx_{0};

  const uint8_t *firmware_{nullptr};
  size_t firmware_len_{0};
  size_t flash_pos_{0};
  size_t flash_block_{0};

  int listen_data_{-1};
  int listen_keepalive_{-1};
  uint32_t listen_retry_{0};
  bool listen_failed_{false};
  Client data_;
  Client keepalive_;
  bool synced_{false};
};

}  // namespace hmgw
