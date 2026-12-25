"""Round colour UI of the web radio for a 240x240 display; the code is in round_ui.cpp."""

import esphome.config_validation as cv
from esphome.components.lvgl.defines import add_lv_use

DEPENDENCIES = ["lvgl"]


def _lvgl_widgets(config):
    # LVGL only compiles widgets that are requested, and round_ui.cpp creates these itself.
    add_lv_use("arc", "bar", "image", "label")
    return config


CONFIG_SCHEMA = cv.All(cv.Schema({}), _lvgl_widgets)


async def to_code(config):
    pass
