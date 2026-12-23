#include "hm_lan_gateway.h"

#include "esphome/components/network/util.h"
#include "esphome/core/log.h"

namespace esphome::hm_lan_gateway {

static const char *const TAG = "hm_lan_gateway";

void HmLanGateway::setup() {
  this->reset_pin_->setup();
  this->address_pref_ = global_preferences->make_preference<uint32_t>(fnv1_hash("hm_lan_gateway_address"), true);
  this->core_.start();
}

void HmLanGateway::loop() {
  this->core_.loop(network::is_connected());
  // Device answers are time critical: no idle time between loops while OpenCCU is connected
  this->high_freq_.set(this->core_.ccu_connected());
  if (millis() - this->last_publish_ >= 250) {
    this->last_publish_ = millis();
    this->publish_();
  }
}

uint32_t HmLanGateway::load_address() {
  uint32_t address = 0;
  return this->address_pref_.load(&address) ? address : 0;
}

void HmLanGateway::save_address(uint32_t address) {
  this->address_pref_.save(&address);
  global_preferences->sync();  // changes once in a lifetime, so write at once
}

void HmLanGateway::on_shutdown() { this->core_.stop(); }

void HmLanGateway::flash_module() {
  if (this->core_.module_ok() && this->core_.firmware_version() == "1.4.1") {
    ESP_LOGI(TAG, "Radio module already runs firmware 1.4.1, nothing to flash");
    return;
  }
  this->core_.request_flash();
}

void HmLanGateway::publish_() {
#ifdef USE_BINARY_SENSOR
  // publish_state() drops repeated values itself
  if (this->connected_sensor_ != nullptr)
    this->connected_sensor_->publish_state(this->core_.ccu_connected());
  if (this->module_sensor_ != nullptr) {
    const auto state = this->core_.state();
    if (state == hmgw::State::READY) {
      this->module_sensor_->publish_state(true);
    } else if (state == hmgw::State::FAILED || state == hmgw::State::WRONG_FIRMWARE) {
      this->module_sensor_->publish_state(false);
    }
  }
#endif
#ifdef USE_TEXT_SENSOR
  const auto update = [](text_sensor::TextSensor *sensor, const std::string &value) {
    if (sensor != nullptr && !value.empty() && (!sensor->has_state() || sensor->get_state() != value))
      sensor->publish_state(value);
  };
  update(this->status_sensor_, this->core_.status());
  update(this->serial_sensor_, this->core_.serial());
  update(this->firmware_sensor_, this->core_.firmware_version());
#endif
}

void HmLanGateway::log(hmgw::LogLevel level, const char *text) {
  switch (level) {
    case hmgw::LogLevel::ERROR:
      ESP_LOGE(TAG, "%s", text);
      break;
    case hmgw::LogLevel::WARN:
      ESP_LOGW(TAG, "%s", text);
      break;
    case hmgw::LogLevel::INFO:
      ESP_LOGI(TAG, "%s", text);
      break;
    default:
      ESP_LOGD(TAG, "%s", text);
      break;
  }
}

void HmLanGateway::dump_config() {
  ESP_LOGCONFIG(TAG, "HomeMatic LAN gateway:\n  Status: %s\n  Radio module: serial %s, firmware %s",
                this->core_.status().c_str(), this->core_.serial().c_str(), this->core_.firmware_version().c_str());
  LOG_PIN("  Reset pin: ", this->reset_pin_);
  this->check_uart_settings(115200);
}

}  // namespace esphome::hm_lan_gateway
