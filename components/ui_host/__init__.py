"""The radio's UIs: shows one of them and passes the core's events and the input on to it."""

from esphome import automation
import esphome.codegen as cg
from esphome.components import select
import esphome.config_validation as cv
from esphome.const import CONF_ID, CONF_NAME, ENTITY_CATEGORY_CONFIG

CONF_UIS = "uis"
CONF_SELECT = "select"

ui_host_ns = cg.esphome_ns.namespace("ui_host")
UiHost = ui_host_ns.class_("UiHost")
Ui = ui_host_ns.class_("Ui")
UiSelect = ui_host_ns.class_("UiSelect", select.Select)

# Triggers without parameters, on_<name>; the C++ enum Event has the same names. See core.yaml for their meaning.
EVENTS = (
    "show", "hide", "wifi_connected", "time_changed", "stations_loaded", "source_changed", "play_started",
    "paused", "idle", "volume_changed", "track_changed", "progress_changed", "cover_changed",
    "setting_changed", "ota_begin", "ota_end", "ota_error", "wake", "up", "down", "enter", "back", "next", "prev",
)  # fmt: skip
CONF_ON_STATION_SELECTED = "on_station_selected"
CONF_ON_OTA_PROGRESS = "on_ota_progress"

TRIGGER = automation.validate_automation(single=True)


def AUTO_LOAD(config):
    return ["select"] if config and len(config.get(CONF_UIS) or []) > 1 else []


def _select_only_with_a_choice(config):
    if len(config[CONF_UIS]) < 2:
        config.pop(CONF_SELECT, None)
    return config


CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(UiHost),
            # Every UI package adds its entry; the first one is shown until another is picked.
            cv.Optional(CONF_UIS, default=[]): cv.ensure_list(
                cv.Schema(
                    {
                        cv.GenerateID(): cv.declare_id(Ui),
                        cv.Required(CONF_NAME): cv.string_strict,
                        cv.Optional(CONF_ON_STATION_SELECTED): TRIGGER,
                        cv.Optional(CONF_ON_OTA_PROGRESS): TRIGGER,
                        **{cv.Optional(f"on_{event}"): TRIGGER for event in EVENTS},
                    }
                )
            ),
            # Entity to pick the UI; left out while there is only one.
            cv.Optional(CONF_SELECT): select.select_schema(UiSelect, entity_category=ENTITY_CATEGORY_CONFIG),
        }
    ),
    _select_only_with_a_choice,
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    for conf in config[CONF_UIS]:
        ui = cg.new_Pvariable(conf[CONF_ID], conf[CONF_NAME])
        cg.add(var.add_ui(ui))
        for event in EVENTS:
            if trigger := conf.get(f"on_{event}"):
                getter = ui.get_trigger(getattr(ui_host_ns, event.upper()))
                await automation.build_automation(getter, [], trigger)
        if trigger := conf.get(CONF_ON_STATION_SELECTED):
            await automation.build_automation(ui.get_station_selected_trigger(), [(cg.bool_, "started")], trigger)
        if trigger := conf.get(CONF_ON_OTA_PROGRESS):
            await automation.build_automation(ui.get_ota_progress_trigger(), [(cg.float_, "percent")], trigger)
    if conf := config.get(CONF_SELECT):
        cg.add_define("USE_UI_HOST_SELECT")
        names = [ui[CONF_NAME] for ui in config[CONF_UIS]]
        cg.add(var.set_select(await select.new_select(conf, var, options=names)))
