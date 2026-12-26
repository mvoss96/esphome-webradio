"""Colour field UI of the web radio for a 160x128 display; the code is in color_ui.cpp."""

import esphome.config_validation as cv

AUTO_LOAD = ["ui_draw"]
DEPENDENCIES = ["lvgl"]
CONFIG_SCHEMA = cv.Schema({})


async def to_code(config):
    pass
