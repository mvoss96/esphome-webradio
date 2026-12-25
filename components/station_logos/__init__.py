"""Download, decode and cache radio station logos for LVGL."""

import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components.lvgl.defines import add_lv_use
from esphome.const import CONF_ID

AUTO_LOAD = ["json"]
DEPENDENCIES = ["network", "lvgl", "psram"]

station_logos_ns = cg.esphome_ns.namespace("station_logos")
StationLogos = station_logos_ns.class_("StationLogos", cg.Component)

CONF_SIZE = "size"
CONF_SLOTS = "slots"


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
            # Logos shown at the same time; each takes a display buffer of the stored size.
            cv.Optional(CONF_SLOTS, default=4): cv.int_range(min=1, max=8),
        }
    ).extend(cv.COMPONENT_SCHEMA),
    _lvgl_widgets,
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add_define("STATION_LOGOS_SIZE", config[CONF_SIZE])
    cg.add_define("STATION_LOGOS_SLOTS", config[CONF_SLOTS])
    cg.add_library("kikuchan98/pngle", "1.1.0")
