#pragma once

#include "gateway_core.h"

#include "esphome/core/component.h"
#include "esphome/core/defines.h"
#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/core/preferences.h"
#include "esphome/components/uart/uart.h"
#ifdef USE_BINARY_SENSOR
#include "esphome/components/binary_sensor/binary_sensor.h"
#endif
#ifdef USE_BUTTON
#include "esphome/components/button/button.h"
#endif
#ifdef USE_TEXT_SENSOR
#include "esphome/components/text_sensor/text_sensor.h"
#endif

#include <string>

namespace esphome::hm_lan_gateway {

class HmLanGateway : public Component, public uart::UARTDevice, protected hmgw::Platform {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  void on_shutdown() override;
  float get_setup_priority() const override { return setup_priority::AFTER_WIFI; }

  void set_reset_pin(GPIOPin *pin) { this->reset_pin_ = pin; }
  void set_ports(uint16_t data_port, uint16_t keepalive_port) { this->core_.set_ports(data_port, keepalive_port); }
  void set_firmware(const uint8_t *image, size_t len) { this->core_.set_firmware(image, len); }

  void reset_module() { this->core_.request_reset(); }
  void flash_module();

#ifdef USE_BINARY_SENSOR
  void set_connected_sensor(binary_sensor::BinarySensor *s) { this->connected_sensor_ = s; }
  void set_module_sensor(binary_sensor::BinarySensor *s) { this->module_sensor_ = s; }
#endif
#ifdef USE_TEXT_SENSOR
  void set_status_sensor(text_sensor::TextSensor *s) { this->status_sensor_ = s; }
  void set_serial_sensor(text_sensor::TextSensor *s) { this->serial_sensor_ = s; }
  void set_firmware_sensor(text_sensor::TextSensor *s) { this->firmware_sensor_ = s; }
#endif

 protected:
  size_t uart_available() override { return this->available(); }
  bool uart_read(uint8_t *data, size_t len) override { return this->read_array(data, len); }
  void uart_write(const uint8_t *data, size_t len) override { this->write_array(data, len); }
  void set_reset(bool hold) override { this->reset_pin_->digital_write(!hold); }
  uint32_t now_ms() override { return millis(); }
  void log(hmgw::LogLevel level, const char *text) override;
  uint32_t load_address() override;
  void save_address(uint32_t address) override;

  void publish_();

  hmgw::GatewayCore core_{this};
  GPIOPin *reset_pin_{nullptr};
  HighFrequencyLoopRequester high_freq_;
  uint32_t last_publish_{0};
  ESPPreferenceObject address_pref_;
#ifdef USE_BINARY_SENSOR
  binary_sensor::BinarySensor *connected_sensor_{nullptr};
  binary_sensor::BinarySensor *module_sensor_{nullptr};
#endif
#ifdef USE_TEXT_SENSOR
  text_sensor::TextSensor *status_sensor_{nullptr};
  text_sensor::TextSensor *serial_sensor_{nullptr};
  text_sensor::TextSensor *firmware_sensor_{nullptr};
#endif
};

#ifdef USE_BUTTON
class ResetButton : public button::Button, public Parented<HmLanGateway> {
 protected:
  void press_action() override { this->parent_->reset_module(); }
};

class FlashButton : public button::Button, public Parented<HmLanGateway> {
 protected:
  void press_action() override { this->parent_->flash_module(); }
};
#endif

}  // namespace esphome::hm_lan_gateway
