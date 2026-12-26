"""Download, decode and cache radio station logos for LVGL."""

import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components.esp32 import add_partition
from esphome.components.lvgl.defines import add_lv_use
from esphome.const import CONF_ID

AUTO_LOAD = ["json"]
DEPENDENCIES = ["network", "lvgl", "psram"]

station_logos_ns = cg.esphome_ns.namespace("station_logos")
StationLogos = station_logos_ns.class_("StationLogos", cg.Component)

CONF_SIZE = "size"
PARTITION_SIZE = 0x180000


def _lvgl_widgets(config):
    # LVGL only compiles widgets that are requested; show_logo() uses these.
    add_lv_use("image", "label")
    return config


CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(StationLogos),
            # Side of the stored logos in pixels; the largest size the display shows them at.
            cv.Optional(CONF_SIZE, default=74): cv.int_range(min=16, max=200),
        }
    ).extend(cv.COMPONENT_SCHEMA),
    _lvgl_widgets,
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add_define("STATION_LOGOS_SIZE", config[CONF_SIZE])
    # ESPHome shrinks the two app partitions to make room.
    add_partition("logos", "data", "spiffs", PARTITION_SIZE)
    cg.add_library("kikuchan98/pngle", "1.1.0")
