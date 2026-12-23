"""HomeMatic (BidCos-RF) LAN gateway with an HM-MOD-RPI-PCB radio module, for OpenCCU / RaspberryMatic."""

import hashlib
import logging

import esphome.codegen as cg
from esphome import external_files, pins
from esphome.components import binary_sensor, button, socket, text_sensor, uart
import esphome.config_validation as cv
from esphome.const import (
    CONF_ID,
    CONF_PORT,
    CONF_RESET_PIN,
    CONF_STATUS,
    DEVICE_CLASS_CONNECTIVITY,
    DEVICE_CLASS_RESTART,
    ENTITY_CATEGORY_CONFIG,
    ENTITY_CATEGORY_DIAGNOSTIC,
)

_LOGGER = logging.getLogger(__name__)

DEPENDENCIES = ["uart", "network", "esp32"]
AUTO_LOAD = ["binary_sensor", "button", "socket", "text_sensor"]

CONF_CONNECTED = "connected"
CONF_FLASH_BUTTON = "flash_button"
CONF_KEEPALIVE_PORT = "keepalive_port"
CONF_MODULE = "module"
CONF_MODULE_FIRMWARE = "module_firmware"
CONF_RAW_DATA_ID = "raw_data_id"
CONF_RESET_BUTTON = "reset_button"
CONF_SERIAL = "serial"

# eQ-3's HomeMatic-only firmware 1.4.1 for the HM-MOD-RPI-PCB. Downloaded from eQ-3's own repository
# while building, not part of this component (license: HMSL, see github.com/eq-3/occu).
FIRMWARE_URL = "https://raw.githubusercontent.com/eq-3/occu/master/firmware/HM-MOD-UART/coprocessor_update.eq3"
FIRMWARE_SHA256 = "4eada9042136bfba9b609f99d2b51b7eee87eb68ceab42d3a6a8038340701b2d"

hm_lan_gateway_ns = cg.esphome_ns.namespace("hm_lan_gateway")
HmLanGateway = hm_lan_gateway_ns.class_("HmLanGateway", cg.Component, uart.UARTDevice)
ResetButton = hm_lan_gateway_ns.class_("ResetButton", button.Button)
FlashButton = hm_lan_gateway_ns.class_("FlashButton", button.Button)


def _consume_sockets(config):
    socket.consume_sockets(4, "hm_lan_gateway")(config)
    socket.consume_sockets(2, "hm_lan_gateway", socket.SocketType.TCP_LISTEN)(config)
    return config


CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(HmLanGateway),
            cv.Required(CONF_RESET_PIN): pins.gpio_output_pin_schema,
            cv.Optional(CONF_PORT, default=2000): cv.port,
            cv.Optional(CONF_KEEPALIVE_PORT, default=2001): cv.port,
            cv.Optional(CONF_CONNECTED): binary_sensor.binary_sensor_schema(
                device_class=DEVICE_CLASS_CONNECTIVITY
            ),
            cv.Optional(CONF_MODULE): binary_sensor.binary_sensor_schema(
                device_class=DEVICE_CLASS_CONNECTIVITY,
                entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            ),
            cv.Optional(CONF_STATUS): text_sensor.text_sensor_schema(
                icon="mdi:radio-tower", entity_category=ENTITY_CATEGORY_DIAGNOSTIC
            ),
            cv.Optional(CONF_SERIAL): text_sensor.text_sensor_schema(
                icon="mdi:identifier", entity_category=ENTITY_CATEGORY_DIAGNOSTIC
            ),
            cv.Optional(CONF_MODULE_FIRMWARE): text_sensor.text_sensor_schema(
                icon="mdi:chip", entity_category=ENTITY_CATEGORY_DIAGNOSTIC
            ),
            cv.Optional(CONF_RESET_BUTTON): button.button_schema(
                ResetButton,
                device_class=DEVICE_CLASS_RESTART,
                entity_category=ENTITY_CATEGORY_CONFIG,
            ),
            # Puts the module firmware (44 kB) into the build
            cv.Optional(CONF_FLASH_BUTTON): button.button_schema(
                FlashButton, icon="mdi:flash", entity_category=ENTITY_CATEGORY_CONFIG
            ).extend({cv.GenerateID(CONF_RAW_DATA_ID): cv.declare_id(cg.uint8)}),
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
    .extend(uart.UART_DEVICE_SCHEMA),
    _consume_sockets,
)

FINAL_VALIDATE_SCHEMA = uart.final_validate_device_schema(
    "hm_lan_gateway", baud_rate=115200, require_tx=True, require_rx=True
)


def _load_firmware() -> bytes:
    path = external_files.compute_local_file_dir("hm_lan_gateway") / "coprocessor_update_1.4.1.eq3"
    content = external_files.download_content(FIRMWARE_URL, path)
    if hashlib.sha256(content).hexdigest() != FIRMWARE_SHA256:
        raise cv.Invalid(
            "Die Modul-Firmware von eQ-3 hat sich geaendert oder ist beschaedigt. "
            "Entferne flash_button oder melde das Problem."
        )
    # The file is hex text: repeated [2 bytes length][data]
    return bytes.fromhex("".join(content.decode("ascii").split()))


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await uart.register_uart_device(var, config)

    cg.add(var.set_reset_pin(await cg.gpio_pin_expression(config[CONF_RESET_PIN])))
    cg.add(var.set_ports(config[CONF_PORT], config[CONF_KEEPALIVE_PORT]))

    if conf := config.get(CONF_CONNECTED):
        cg.add(var.set_connected_sensor(await binary_sensor.new_binary_sensor(conf)))
    if conf := config.get(CONF_MODULE):
        cg.add(var.set_module_sensor(await binary_sensor.new_binary_sensor(conf)))
    if conf := config.get(CONF_STATUS):
        cg.add(var.set_status_sensor(await text_sensor.new_text_sensor(conf)))
    if conf := config.get(CONF_SERIAL):
        cg.add(var.set_serial_sensor(await text_sensor.new_text_sensor(conf)))
    if conf := config.get(CONF_MODULE_FIRMWARE):
        cg.add(var.set_firmware_sensor(await text_sensor.new_text_sensor(conf)))
    if conf := config.get(CONF_RESET_BUTTON):
        btn = await button.new_button(conf)
        await cg.register_parented(btn, config[CONF_ID])
    if conf := config.get(CONF_FLASH_BUTTON):
        btn = await button.new_button(conf)
        await cg.register_parented(btn, config[CONF_ID])
        data = _load_firmware()
        array = cg.progmem_array(conf[CONF_RAW_DATA_ID], list(data))
        cg.add(var.set_firmware(array, len(data)))
