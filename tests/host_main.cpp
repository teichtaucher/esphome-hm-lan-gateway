// Runs the gateway core on a PC. fd 3 = serial line, fd 4 = reset line ('1' = held)
#include "../components/hm_lan_gateway/gateway_core.h"
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iterator>
#include <sys/ioctl.h>
#include <unistd.h>
using namespace hmgw;
static volatile bool flash_req = false, net = true, quit_ = false;
struct P : Platform {
  size_t uart_available() override { int n = 0; ioctl(3, FIONREAD, &n); return n; }
  bool uart_read(uint8_t *d, size_t l) override { return read(3, d, l) == (ssize_t) l; }
  void uart_write(const uint8_t *d, size_t l) override { while (l) { ssize_t n = write(3, d, l); if (n <= 0) exit(1); d += n; l -= n; } }
  void set_reset(bool h) override { if (write(4, h ? "1" : "0", 1) != 1) exit(1); }
  uint32_t now_ms() override { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint32_t) (t.tv_sec * 1000ULL + t.tv_nsec / 1000000); }
  uint32_t load_address() override { unsigned a = 0; std::ifstream(getenv("ADDR_FILE") ? getenv("ADDR_FILE") : "/dev/null") >> a; return a; }
  void save_address(uint32_t a) override { std::ofstream(getenv("ADDR_FILE") ? getenv("ADDR_FILE") : "/dev/null") << a; }
  void log(LogLevel l, const char *t) override { printf("GW[%d] %s\n", (int) l, t); fflush(stdout); }
};
int main(int argc, char **argv) {
  signal(SIGUSR1, [](int) { flash_req = true; });
  signal(SIGUSR2, [](int) { net = !net; });
  signal(SIGTERM, [](int) { quit_ = true; });
  P p; GatewayCore g(&p);
  g.set_ports(atoi(argv[1]), atoi(argv[2]));
  std::vector<uint8_t> fw;
  if (argc > 3) { std::ifstream f(argv[3], std::ios::binary); fw.assign(std::istreambuf_iterator<char>(f), {}); g.set_firmware(fw.data(), fw.size()); }
  g.start();
  std::string last;
  while (!quit_) {
    if (flash_req) { flash_req = false; printf("FLASH %d\n", g.request_flash()); }
    g.loop(net);
    if (g.status() != last) { last = g.status(); printf("STATUS %s\n", last.c_str()); fflush(stdout); }
    usleep(1000);
  }
  g.stop();
}
