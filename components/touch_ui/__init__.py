"""Touch UI of the web radio for an 800x480 display; the code is in touch_ui.cpp."""

import esphome.config_validation as cv

AUTO_LOAD = ["ui_draw"]
DEPENDENCIES = ["lvgl"]
CONFIG_SCHEMA = cv.Schema({})


async def to_code(config):
    pass
