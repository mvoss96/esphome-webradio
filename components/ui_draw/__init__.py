"""Drawing helpers shared by color_ui and touch_ui, which load it themselves; the code is in ui_draw.cpp."""

import esphome.config_validation as cv

DEPENDENCIES = ["lvgl"]
CONFIG_SCHEMA = cv.Schema({})


async def to_code(config):
    pass
