import re

import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import (
    uart,
    sensor,
    binary_sensor,
    button,
    switch,
    select,
    number,
    climate,
    text_sensor,
)
from esphome.const import (
    CONF_ID,
    DEVICE_CLASS_TEMPERATURE,
    STATE_CLASS_MEASUREMENT,
    STATE_CLASS_TOTAL_INCREASING,
    DEVICE_CLASS_ENERGY,
    DEVICE_CLASS_POWER,
    DEVICE_CLASS_HUMIDITY,
    DEVICE_CLASS_VOLTAGE,
    DEVICE_CLASS_CURRENT,
    UNIT_CELSIUS,
    UNIT_PERCENT,
    UNIT_WATT,
    UNIT_VOLT,
    UNIT_AMPERE,
    CONF_UNIT_OF_MEASUREMENT,
    CONF_DEVICE_CLASS,
    CONF_FILTERS,
    CONF_FLOW_CONTROL_PIN,
    ENTITY_CATEGORY_DIAGNOSTIC,
    DEVICE_CLASS_PROBLEM,
)
from esphome.core import CORE, Lambda
from esphome.cpp_helpers import gpio_pin_expression
from esphome import pins

CODEOWNERS = ["matthias882", "lanwin", "omerfaruk-aran"]
DEPENDENCIES = ["uart"]
AUTO_LOAD = ["sensor", "binary_sensor", "button", "switch", "select", "number", "climate", "text_sensor"]
MULTI_CONF = False

CONF_SAMSUNG_AC_ID = "samsung_ac_id"

samsung_ac = cg.esphome_ns.namespace("samsung_ac")
Samsung_AC = samsung_ac.class_("Samsung_AC", cg.PollingComponent, uart.UARTDevice)
Samsung_AC_Device = samsung_ac.class_("Samsung_AC_Device")
Samsung_AC_Button = samsung_ac.class_("Samsung_AC_Button", button.Button)
Samsung_AC_Switch = samsung_ac.class_("Samsung_AC_Switch", switch.Switch)
Samsung_AC_Display_Light_Switch = samsung_ac.class_(
    "Samsung_AC_Display_Light_Switch", switch.Switch
)
Samsung_AC_Mode_Select = samsung_ac.class_("Samsung_AC_Mode_Select", select.Select)
Samsung_AC_Water_Heater_Mode_Select = samsung_ac.class_(
    "Samsung_AC_Water_Heater_Mode_Select", select.Select
)
Samsung_AC_Number = samsung_ac.class_("Samsung_AC_Number", number.Number)
Samsung_AC_Climate = samsung_ac.class_("Samsung_AC_Climate", climate.Climate)
Samsung_AC_External_Temperature = samsung_ac.class_(
    "Samsung_AC_External_Temperature", cg.Component, switch.Switch
)

# not sure why select.select_schema did not work yet
SELECT_MODE_SCHEMA = select.select_schema(Samsung_AC_Mode_Select)
SELECT_WATER_HEATER_MODE_SCHEMA = select.select_schema(
    Samsung_AC_Water_Heater_Mode_Select
)

NUMBER_SCHEMA = number.number_schema(Samsung_AC_Number).extend(
    {cv.GenerateID(): cv.declare_id(Samsung_AC_Number)}
)

CLIMATE_SCHEMA = climate.climate_schema(Samsung_AC_Climate)

CONF_DEVICE_ID = "samsung_ac_device_id"
CONF_DEVICE_ADDRESS = "address"
CONF_LOCAL_DEVICE_ADDRESS = "device_address"
CONF_DEVICE_ROOM_TEMPERATURE = "room_temperature"
CONF_DEVICE_ROOM_TEMPERATURE_OFFSET = "room_temperature_offset"
CONF_DEVICE_TARGET_TEMPERATURE = "target_temperature"
CONF_DEVICE_WATER_OUTLET_TARGET = "water_outlet_target"
CONF_DEVICE_OUTDOOR_TEMPERATURE = "outdoor_temperature"
CONF_DEVICE_INDOOR_EVA_IN_TEMPERATURE = "indoor_eva_in_temperature"
CONF_DEVICE_INDOOR_EVA_OUT_TEMPERATURE = "indoor_eva_out_temperature"
CONF_DEVICE_WATER_TEMPERATURE = "water_temperature"
CONF_DEVICE_WATER_TARGET_TEMPERATURE = "water_target_temperature"
CONF_DEVICE_POWER = "power"
CONF_DEVICE_AUTOMATIC_CLEANING = "automatic_cleaning"
CONF_DEVICE_SILENCE_MODE = "silence_mode"
CONF_DEVICE_DISPLAY_LIGHT = "display_light"
CONF_DISPLAY_STATE_VALID = "state_valid"
CONF_DISPLAY_REFRESH = "refresh"
CONF_DEVICE_WATER_HEATER_POWER = "water_heater_power"
CONF_DEVICE_MODE = "mode"
CONF_DEVICE_WATER_HEATER_MODE = "water_heater_mode"
CONF_DEVICE_CLIMATE = "climate"
CONF_DEVICE_ROOM_HUMIDITY = "room_humidity"
CONF_DEVICE_CUSTOM = "custom_sensor"
CONF_DEVICE_CUSTOM_MESSAGE = "message"
CONF_DEVICE_CUSTOM_RAW_FILTERS = "raw_filters"
CONF_DEVICE_CUSTOM_TYPE = "type"
CONF_NASA_SERVICE_TELEMETRY = "nasa_service_telemetry"
CONF_DEVICE_ERROR_CODE = "error_code"
CONF_DEVICE_OUT_CONTROL_WATTMETER_ALL_UNIT_ACCUM = "outdoor_instantaneous_power"
CONF_DEVICE_OUT_CONTROL_WATTMETER_1W_1MIN_SUM = "outdoor_cumulative_energy"
CONF_DEVICE_OUT_SENSOR_CT1 = "outdoor_current"
CONF_DEVICE_OUT_SENSOR_VOLTAGE = "outdoor_voltage"
CONF_MAP_AUTO_TO_HEAT_COOL = "map_auto_to_heat_cool"
CONF_DEBUG_LOG_MESSAGES_ON_CHANGE = "debug_log_messages_on_change"
CONF_NON_NASA_TX_DELAY_MS = "non_nasa_tx_delay_ms"
CONF_FLOW_CONTROL_TX_DELAY_MS = "flow_control_tx_delay_ms"
CONF_DEVICE_FILTER_RESET = "filter_reset"
CONF_DEVICE_FILTER_WARNING = "filter_warning"
CONF_DEVICE_DEFROSTING = "defrosting"

FIXED_NASA_SENSOR_MESSAGES = {
    CONF_DEVICE_ERROR_CODE: 0x8235,
    CONF_DEVICE_OUT_SENSOR_CT1: 0x8217,
    CONF_DEVICE_OUT_SENSOR_VOLTAGE: 0x24FC,
}


# Named binary sensors backed by a NASA message (NASA only)
NASA_BINARY_SENSORS = {
    # NASA_FILTER_WARNING, cleared by filter_reset (0x4025). Non-NASA publishes the filter bit of
    # Cmd20 under the same number; filter_reset clears it there with a bit of the control message.
    CONF_DEVICE_FILTER_WARNING: 0x4027,
    CONF_DEVICE_DEFROSTING: 0x402E,  # ENUM_IN_STATE_DEFROST_MODE
}

CONF_CAPABILITIES = "capabilities"
CONF_CAPABILITIES_FAN_MODES = "fan_modes"
CONF_CAPABILITIES_HORIZONTAL_SWING = "horizontal_swing"
CONF_CAPABILITIES_VERTICAL_SWING = "vertical_swing"
CONF_CAPABILITIES_TURBO_MODE = "turbo_mode"
CONF_CAPABILITIES_FAN_MODE_MEDIUM = "fan_mode_medium"
CONF_CAPABILITIES_HVAC_ACTION = "hvac_action"
CONF_CAPABILITIES_DEFROSTING_ACTION = "defrosting_action"

CONF_PRESETS = "presets"
CONF_PRESET_NAME = "name"
CONF_PRESET_ENABLED = "enabled"
CONF_PRESET_VALUE = "value"
CONF_PRESET_WIRED_CONTROLLER = "wired_controller"

CONF_DEVICE_OUT_OPERATION_ODU_MODE_TEXT = "outdoor_operation_odu_mode"
CONF_DEVICE_OUT_OPERATION_HEATCOOL_TEXT = "outdoor_operation_heatcool"


def validate_wired_controller_sleep(conf):
    # The wired controller Sleep always makes the unit report 0x4060 = 1
    if conf.get(CONF_PRESET_WIRED_CONTROLLER, False) and conf[CONF_PRESET_VALUE] != 1:
        raise cv.Invalid(
            f"'{CONF_PRESET_VALUE}' must be 1 when '{CONF_PRESET_WIRED_CONTROLLER}' is enabled"
        )
    return conf


def preset_entry(name: str, value: int, displayName: str):
    extra = {}
    if name == "sleep":
        # NASA only: set Sleep through 0x4048, like the wired controller does
        extra[cv.Optional(CONF_PRESET_WIRED_CONTROLLER, default=False)] = cv.boolean
    return (
        cv.Optional(name, default=False),
        cv.Any(
            cv.boolean,
            cv.All(
                {
                    cv.Optional(CONF_PRESET_ENABLED, default=False): cv.boolean,
                    cv.Optional(CONF_PRESET_NAME, default=displayName): cv.string,
                    cv.Optional(CONF_PRESET_VALUE, default=value): cv.int_,
                    **extra,
                },
                validate_wired_controller_sleep,
            ),
        ),
    )


PRESETS = {
    "sleep": {"value": 1, "displayName": "Sleep"},
    "quiet": {"value": 2, "displayName": "Quiet"},
    "fast": {"value": 3, "displayName": "Fast"},
    "longreach": {"value": 6, "displayName": "LongReach"},
    "eco": {"value": 7, "displayName": "Eco"},
    "windfree": {"value": 9, "displayName": "WindFree"},
}

ReportedPreset = samsung_ac.enum("ReportedPreset", is_class=True)
REPORTED_PRESETS = {
    "quiet": ReportedPreset.Quiet,
    "fast": ReportedPreset.Fast,
    "windfree": ReportedPreset.WindFree,
}

CAPABILITIES_SCHEMA = cv.Schema(
    {
        cv.Optional(CONF_CAPABILITIES_FAN_MODES, default=True): cv.boolean,
        cv.Optional(CONF_CAPABILITIES_HORIZONTAL_SWING, default=False): cv.boolean,
        cv.Optional(CONF_CAPABILITIES_VERTICAL_SWING, default=False): cv.boolean,
        cv.Optional(CONF_CAPABILITIES_TURBO_MODE, default=True): cv.boolean,
        cv.Optional(CONF_CAPABILITIES_FAN_MODE_MEDIUM, default=False): cv.boolean,
        cv.Optional(CONF_CAPABILITIES_HVAC_ACTION, default=False): cv.boolean,
        cv.Optional(CONF_CAPABILITIES_DEFROSTING_ACTION, default=False): cv.boolean,
        cv.Optional(CONF_PRESETS): cv.Schema(
            dict(
                [
                    preset_entry(
                        name, PRESETS[name]["value"], PRESETS[name]["displayName"]
                    )
                    for name in PRESETS
                ]
            )
        ),
    }
)

CUSTOM_NUMERIC_SENSOR_SCHEMA = sensor.sensor_schema().extend(
    {
        cv.Required(CONF_DEVICE_CUSTOM_MESSAGE): cv.hex_int,
        cv.Optional(CONF_DEVICE_CUSTOM_TYPE, default="sensor"): cv.one_of(
            "sensor",
            lower=True,
        ),
    }
)

CUSTOM_BINARY_SENSOR_SCHEMA = binary_sensor.binary_sensor_schema().extend(
    {
        cv.Required(CONF_DEVICE_CUSTOM_MESSAGE): cv.hex_int,
        cv.Required(CONF_DEVICE_CUSTOM_TYPE): cv.one_of(
            "binary",
            lower=True,
        ),
    }
)

CUSTOM_SENSOR_SCHEMA = cv.Any(
    CUSTOM_NUMERIC_SENSOR_SCHEMA,
    CUSTOM_BINARY_SENSOR_SCHEMA,
)

NASA_SERVICE_TELEMETRY_SCHEMA = cv.typed_schema(
    {
        "sensor": sensor.sensor_schema(entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
        "binary": binary_sensor.binary_sensor_schema(),
        "text": text_sensor.text_sensor_schema(entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
    }
)


def _service_telemetry_entry(config):
    config = config.copy()
    message = cv.hex_int(config.pop(CONF_DEVICE_CUSTOM_MESSAGE))
    return {**NASA_SERVICE_TELEMETRY_SCHEMA(config), CONF_DEVICE_CUSTOM_MESSAGE: message}


def custom_sensor_schema(
    message: int,
    unit_of_measurement=cv.UNDEFINED,
    icon=cv.UNDEFINED,
    accuracy_decimals=cv.UNDEFINED,
    device_class=cv.UNDEFINED,
    state_class=cv.UNDEFINED,
    entity_category=cv.UNDEFINED,
    raw_filters=None,
):
    if raw_filters is None:
        raw_filters = []

    schema = sensor.sensor_schema(
        unit_of_measurement=unit_of_measurement,
        icon=icon,
        accuracy_decimals=accuracy_decimals,
        device_class=device_class,
        state_class=state_class,
        entity_category=entity_category,
    ).extend(
        {
            cv.Optional(CONF_DEVICE_CUSTOM_MESSAGE, default=message): cv.hex_int,
            cv.Optional(
                CONF_DEVICE_CUSTOM_RAW_FILTERS, default=raw_filters
            ): sensor.validate_filters,
        }
    )

    return schema


def temperature_sensor_schema(message: int):
    return custom_sensor_schema(
        message=message,
        unit_of_measurement=UNIT_CELSIUS,
        accuracy_decimals=1,
        device_class=DEVICE_CLASS_TEMPERATURE,
        state_class=STATE_CLASS_MEASUREMENT,
        raw_filters=[{"lambda": Lambda("return (int16_t)x;")}, {"multiply": 0.1}],
    )


def humidity_sensor_schema(message: int):
    return custom_sensor_schema(
        message=message,
        unit_of_measurement=UNIT_PERCENT,
        accuracy_decimals=0,
        device_class=DEVICE_CLASS_HUMIDITY,
        state_class=STATE_CLASS_MEASUREMENT,
    )


def error_code_sensor_schema(message: int):
    return custom_sensor_schema(
        message=message,
        unit_of_measurement="",
        accuracy_decimals=0,
        icon="mdi:alert",
        entity_category="diagnostic",
    )


def acknowledged(value):
    if not cv.boolean(value):
        raise cv.Invalid("must be true for this experimental, supervised-only feature")
    return True


def external_address(value, prefix):
    import re

    value = cv.string(value).lower()
    if not re.fullmatch(prefix + r"\.[0-9a-f]{2}\.[0-9a-f]{2}", value):
        raise cv.Invalid(f"expected an individual {prefix}.cc.aa NASA address")
    if "ff" in value.split(".")[1:]:
        raise cv.Invalid("broadcast/wildcard addresses are forbidden")
    return value


def validate_external(config):
    import math

    if not all(math.isfinite(config[key]) for key in ("minimum", "maximum", "max_step", "tolerance")):
        raise cv.Invalid("temperature limits must be finite")
    if config["enable_switch"]["restore_mode"] != "DISABLED":
        raise cv.Invalid("external temperature must start disabled; restore_mode must be DISABLED")
    if config["experimental_verify_reported_4203"] and not config["acknowledge_unverified_control"]:
        raise cv.Invalid("experimental_verify_reported_4203 requires acknowledge_unverified_control: true")
    if config["experimental_release_retry"] and not config["experimental_release_on_stop"]:
        raise cv.Invalid("experimental_release_retry requires experimental_release_on_stop")
    if config["minimum"] >= config["maximum"]:
        raise cv.Invalid("minimum must be below maximum")
    if config["max_age"] < config["update_interval"]:
        raise cv.Invalid("max_age must be at least update_interval")
    for key in ("input_temperature", "sent_temperature", "reported_temperature", "external_reported_temperature", "thermo_demand", "failures"):
        if key in config and config[key][CONF_ID] == config["sensor"]:
            raise cv.Invalid("source sensor cannot be an external temperature diagnostic")
    return config


EXTERNAL_TEMPERATURE_SCHEMA = cv.All(
    cv.Schema({
        cv.Required("experimental"): acknowledged,
        cv.Required("acknowledge_latched_temperature"): acknowledged,
        cv.Required("controller_absent_confirmed"): acknowledged,
        cv.Required("sensor"): cv.use_id(sensor.Sensor),
        cv.Required("source_address"): lambda value: external_address(value, "50"),
        cv.Required("enable_switch"): switch.switch_schema(
            Samsung_AC_External_Temperature, block_inverted=True,
            default_restore_mode="DISABLED", icon="mdi:thermometer-alert",
        ),
        cv.Optional("update_interval", default="45s"): cv.All(cv.positive_time_period_milliseconds, cv.Range(min=cv.TimePeriod(seconds=30), max=cv.TimePeriod(seconds=300))),
        cv.Optional("max_age", default="120s"): cv.All(cv.positive_time_period_milliseconds, cv.Range(min=cv.TimePeriod(seconds=30), max=cv.TimePeriod(seconds=7200))),
        cv.Optional("observe_for", default="60s"): cv.All(cv.positive_time_period_milliseconds, cv.Range(min=cv.TimePeriod(seconds=30), max=cv.TimePeriod(seconds=300))),
        cv.Optional("response_timeout", default="5s"): cv.All(cv.positive_time_period_milliseconds, cv.Range(min=cv.TimePeriod(seconds=1), max=cv.TimePeriod(seconds=10))),
        cv.Optional("verification_timeout", default="300s"): cv.All(cv.positive_time_period_milliseconds, cv.Range(min=cv.TimePeriod(seconds=45), max=cv.TimePeriod(seconds=300))),
        cv.Optional("minimum", default=5): cv.float_range(min=-20, max=60),
        cv.Optional("maximum", default=40): cv.float_range(min=-20, max=60),
        cv.Optional("max_step", default=5): cv.float_range(min=0.1, max=20),
        cv.Optional("tolerance", default=0.5): cv.float_range(min=0.1, max=2),
        cv.Optional("experimental_release_on_stop", default=False): cv.boolean,
        cv.Optional("experimental_release_retry", default=False): cv.boolean,
        cv.Optional("experimental_verify_reported_4203", default=False): cv.boolean,
        cv.Optional("acknowledge_unverified_control", default=False): cv.boolean,
        cv.Optional("debug", default=False): cv.boolean,
        cv.Optional("debug_raw", default=False): cv.boolean,
        **{cv.Optional(key): sensor.sensor_schema(
            unit_of_measurement=UNIT_CELSIUS, accuracy_decimals=1,
            device_class=DEVICE_CLASS_TEMPERATURE, entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ) for key in ("input_temperature", "sent_temperature", "reported_temperature", "external_reported_temperature")},
        cv.Optional("thermo_demand"): sensor.sensor_schema(accuracy_decimals=0, entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
        cv.Optional("failures"): sensor.sensor_schema(accuracy_decimals=0, entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
        **{cv.Optional(key): binary_sensor.binary_sensor_schema(entity_category=ENTITY_CATEGORY_DIAGNOSTIC)
           for key in ("fresh", "reported_match", "external_reported_match")},
        cv.Optional("status"): text_sensor.text_sensor_schema(entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
    }), validate_external,
)


def validate_device(config):
    if "external_room_temperature" in config:
        config[CONF_DEVICE_ADDRESS] = external_address(config[CONF_DEVICE_ADDRESS], "20")
        source = config["external_room_temperature"]["sensor"]
        if CONF_DEVICE_ROOM_TEMPERATURE in config and config[CONF_DEVICE_ROOM_TEMPERATURE][CONF_ID] == source:
            raise cv.Invalid("external source cannot be the unit's own room_temperature")
    if CONF_DEVICE_DISPLAY_LIGHT in config:
        if not re.fullmatch(r"20\.[0-9a-fA-F]{2}\.[0-9a-fA-F]{2}", config[CONF_DEVICE_ADDRESS]):
            raise cv.Invalid("display_light is only supported for NASA indoor devices (20.cc.aa)")
        config[CONF_DEVICE_ADDRESS] = config[CONF_DEVICE_ADDRESS].lower()
    if CONF_DEVICE_SILENCE_MODE in config and len(config[CONF_DEVICE_ADDRESS]) == 2:
        raise cv.Invalid("silence_mode is only supported for NASA devices")
    for key in NASA_BINARY_SENSORS:
        if key == CONF_DEVICE_FILTER_WARNING:
            continue  # Non-NASA indoor units report it in Cmd20
        if key in config and len(config[CONF_DEVICE_ADDRESS]) == 2:
            raise cv.Invalid(f"{key} is only supported for NASA devices")
    return config


DEVICE_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_DEVICE_ID): cv.declare_id(Samsung_AC_Device),
        cv.Optional(CONF_CAPABILITIES): CAPABILITIES_SCHEMA,
        cv.Required(CONF_DEVICE_ADDRESS): cv.string,
        cv.Optional("external_room_temperature"): EXTERNAL_TEMPERATURE_SCHEMA,
        cv.Optional(CONF_DEVICE_ROOM_TEMPERATURE): sensor.sensor_schema(
            unit_of_measurement=UNIT_CELSIUS,
            accuracy_decimals=1,
            device_class=DEVICE_CLASS_TEMPERATURE,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_DEVICE_ROOM_TEMPERATURE_OFFSET): cv.float_,
        cv.Optional(CONF_DEVICE_OUTDOOR_TEMPERATURE): sensor.sensor_schema(
            unit_of_measurement=UNIT_CELSIUS,
            accuracy_decimals=1,
            device_class=DEVICE_CLASS_TEMPERATURE,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_DEVICE_INDOOR_EVA_IN_TEMPERATURE): sensor.sensor_schema(
            unit_of_measurement=UNIT_CELSIUS,
            accuracy_decimals=1,
            device_class=DEVICE_CLASS_TEMPERATURE,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_DEVICE_INDOOR_EVA_OUT_TEMPERATURE): sensor.sensor_schema(
            unit_of_measurement=UNIT_CELSIUS,
            accuracy_decimals=1,
            device_class=DEVICE_CLASS_TEMPERATURE,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_DEVICE_ERROR_CODE): error_code_sensor_schema(0x8235),
        cv.Optional(CONF_DEVICE_TARGET_TEMPERATURE): NUMBER_SCHEMA,
        cv.Optional(CONF_DEVICE_WATER_OUTLET_TARGET): NUMBER_SCHEMA,
        cv.Optional(CONF_DEVICE_WATER_TARGET_TEMPERATURE): NUMBER_SCHEMA,
        cv.Optional(CONF_DEVICE_POWER): switch.switch_schema(
            Samsung_AC_Switch, icon="mdi:power"
        ),
        cv.Optional(CONF_DEVICE_AUTOMATIC_CLEANING): switch.switch_schema(
            Samsung_AC_Switch, icon="mdi:broom"
        ),
        cv.Optional(CONF_DEVICE_SILENCE_MODE): switch.switch_schema(
            Samsung_AC_Switch, icon="mdi:volume-off"
        ),
        cv.Optional(CONF_DEVICE_DISPLAY_LIGHT): switch.switch_schema(
            Samsung_AC_Display_Light_Switch,
            block_inverted=True,
            default_restore_mode="DISABLED",
            icon="mdi:lightbulb-outline",
        ).extend(
            {
                cv.Optional(CONF_DISPLAY_STATE_VALID): binary_sensor.binary_sensor_schema(
                    icon="mdi:check-network-outline",
                    entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
                ),
                cv.Optional(CONF_DISPLAY_REFRESH): button.button_schema(
                    Samsung_AC_Button, icon="mdi:refresh"
                ),
            }
        ),
        cv.Optional(CONF_DEVICE_FILTER_WARNING): binary_sensor.binary_sensor_schema(
            device_class=DEVICE_CLASS_PROBLEM,
            icon="mdi:air-filter",
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
        cv.Optional(CONF_DEVICE_DEFROSTING): binary_sensor.binary_sensor_schema(
            icon="mdi:snowflake-melt",
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
        cv.Optional(CONF_DEVICE_FILTER_RESET): button.button_schema(
            Samsung_AC_Button, icon="mdi:air-filter"
        ),
        cv.Optional(CONF_DEVICE_WATER_HEATER_POWER): switch.switch_schema(
            Samsung_AC_Switch
        ),
        cv.Optional(CONF_DEVICE_MODE): SELECT_MODE_SCHEMA,
        cv.Optional(CONF_DEVICE_WATER_HEATER_MODE): SELECT_WATER_HEATER_MODE_SCHEMA,
        cv.Optional(CONF_DEVICE_CLIMATE): CLIMATE_SCHEMA,
        cv.Optional(CONF_MAP_AUTO_TO_HEAT_COOL, default=False): cv.boolean,
        cv.Optional(CONF_DEVICE_CUSTOM, default=[]): cv.ensure_list(
            CUSTOM_SENSOR_SCHEMA
        ),
        cv.Optional(CONF_NASA_SERVICE_TELEMETRY): cv.ensure_list(_service_telemetry_entry),
        # keep CUSTOM_SENSOR_KEYS in sync with these
        cv.Optional(CONF_DEVICE_WATER_TEMPERATURE): temperature_sensor_schema(0x4237),
        cv.Optional(CONF_DEVICE_ROOM_HUMIDITY): humidity_sensor_schema(0x4038),
        cv.Optional(
            CONF_DEVICE_OUT_CONTROL_WATTMETER_ALL_UNIT_ACCUM
        ): sensor.sensor_schema(
            unit_of_measurement=UNIT_WATT,
            accuracy_decimals=1,
            device_class=DEVICE_CLASS_POWER,
            state_class=STATE_CLASS_MEASUREMENT,
            icon="mdi:flash",
        ),
        cv.Optional(
            CONF_DEVICE_OUT_CONTROL_WATTMETER_1W_1MIN_SUM
        ): sensor.sensor_schema(
            unit_of_measurement="kWh",
            accuracy_decimals=3,
            device_class=DEVICE_CLASS_ENERGY,
            state_class=STATE_CLASS_TOTAL_INCREASING,
            icon="mdi:counter",
        ).extend(
            {
                cv.Optional(
                    CONF_FILTERS, default=[{"multiply": 0.001}]
                ): sensor.validate_filters
            }
        ),
        cv.Optional(CONF_DEVICE_OUT_SENSOR_CT1): sensor.sensor_schema(
            unit_of_measurement=UNIT_AMPERE,
            accuracy_decimals=2,
            device_class=DEVICE_CLASS_CURRENT,
            state_class=STATE_CLASS_MEASUREMENT,
            icon="mdi:current-ac",
        ).extend(
            {
                cv.Optional(CONF_DEVICE_CUSTOM_MESSAGE, default=0x8217): cv.hex_int,
                cv.Optional(
                    CONF_FILTERS, default=[{"multiply": 0.1}]
                ): sensor.validate_filters,
            }
        ),
        cv.Optional(CONF_DEVICE_OUT_SENSOR_VOLTAGE): sensor.sensor_schema(
            unit_of_measurement=UNIT_VOLT,
            accuracy_decimals=1,
            device_class=DEVICE_CLASS_VOLTAGE,
            state_class=STATE_CLASS_MEASUREMENT,
            icon="mdi:flash",
        ).extend(
            {
                cv.Optional(CONF_DEVICE_CUSTOM_MESSAGE, default=0x24FC): cv.hex_int,
            }
        ),
        cv.Optional(
            CONF_DEVICE_OUT_OPERATION_ODU_MODE_TEXT
        ): text_sensor.text_sensor_schema(
            icon="mdi:fan",
            entity_category="diagnostic",
        ),
        cv.Optional(
            CONF_DEVICE_OUT_OPERATION_HEATCOOL_TEXT
        ): text_sensor.text_sensor_schema(
            icon="mdi:thermometer",
            entity_category="diagnostic",
        ),
    }
)
DEVICE_SCHEMA = cv.All(DEVICE_SCHEMA, validate_device)

CUSTOM_SENSOR_KEYS = [
    CONF_DEVICE_WATER_TEMPERATURE,
    CONF_DEVICE_ROOM_HUMIDITY,
]

CONF_DEVICES = "devices"
CONF_TELEMETRY = "telemetry"

CONF_DEBUG_MQTT_HOST = "debug_mqtt_host"
CONF_DEBUG_MQTT_PORT = "debug_mqtt_port"
CONF_DEBUG_MQTT_USERNAME = "debug_mqtt_username"
CONF_DEBUG_MQTT_PASSWORD = "debug_mqtt_password"

CONF_DEBUG_LOG_MESSAGES = "debug_log_messages"
CONF_DEBUG_LOG_MESSAGES_RAW = "debug_log_messages_raw"
CONF_DEBUG_LOG_DIAGNOSTICS = "debug_log_diagnostics"

CONF_NON_NASA_KEEPALIVE = "non_nasa_keepalive"
CONF_NON_NASA_POWER_SOURCE = "non_nasa_power_source"
CONF_NON_NASA_POWER_SPLIT = "non_nasa_power_split"
CONF_NON_NASA_MAINS_VOLTAGE = "non_nasa_mains_voltage"
CONF_NON_NASA_ENERGY_COUNTER = "non_nasa_energy_counter"

NonNasaPowerSource = samsung_ac.enum("NonNasaPowerSource", is_class=True)
NON_NASA_POWER_SOURCES = {
    "auto": NonNasaPowerSource.Auto,
    "cmd8d": NonNasaPowerSource.Cmd8D,
    "cmda5": NonNasaPowerSource.CmdA5,
    "cmdf3": NonNasaPowerSource.CmdF3,
}

NonNasaPowerSplit = samsung_ac.enum("NonNasaPowerSplit", is_class=True)
NON_NASA_POWER_SPLITS = {
    "none": NonNasaPowerSplit.Off,
    "capacity": NonNasaPowerSplit.Capacity,
    "valve": NonNasaPowerSplit.Valve,
    "heat": NonNasaPowerSplit.Heat,
}

CONF_DEBUG_LOG_UNDEFINED_MESSAGES = "debug_log_undefined_messages"


def validate_local_device_address(value):
    value = cv.string(value).lower()
    if not re.fullmatch(r"[0-9a-f]{2}\.[0-9a-f]{2}\.[0-9a-f]{2}", value):
        raise cv.Invalid("device_address must be a NASA address in the format kk.cc.aa")
    if value[:2] not in {"50", "60", "62", "65", "6a", "80"}:
        raise cv.Invalid("device_address must use a NASA controller address class (50, 60, 62, 65, 6a, 80)")
    return value


def validate_local_address_conflicts(config):
    local = config[CONF_LOCAL_DEVICE_ADDRESS]
    for device in config[CONF_DEVICES]:
        if device[CONF_DEVICE_ADDRESS].lower() == local:
            raise cv.Invalid("device_address must not match a configured device address")
    return config


def _service_telemetry_defaults(prefix, outdoor, configured_codes):
    if outdoor:
        readings = (
            (0x8017, "Hot Gas Valve 1 Drive", "binary", None, None),
            (0x8046, "Test Completed", "binary", None, None),
            (0x8206, "High Pressure", "sensor", "kgf/cm²", None),
            (0x8208, "Low Pressure", "sensor", "kgf/cm²", None),
            (0x821C, "Liquid Line Temperature", "sensor", UNIT_CELSIUS, DEVICE_CLASS_TEMPERATURE),
            *((0x8228 + channel, f"EEV {channel} Position", "sensor", None, None)
              for channel in range(1, 6)),
            (0x82F5, "Overload Detection", "text", None, None),
        )
    else:
        readings = (
            (0x4027, "Filter Warning", "binary", None, DEVICE_CLASS_PROBLEM),
            (0x4028, "Thermal Demand", "binary", None, None),
            (0x4076, "Selected Room Sensor", "text", None, None),
            (0x4217, "EEV 1 Position", "sensor", None, None),
            (0x4218, "EEV 2 Position", "sensor", None, None),
            (0x461E, "Error History", "text", None, None),
        )

    entities = []
    for message, label, kind, unit, device_class in readings:
        if message in configured_codes:
            continue
        entity = {
            "name": f"{prefix} {label}",
            CONF_DEVICE_CUSTOM_MESSAGE: message,
            CONF_DEVICE_CUSTOM_TYPE: kind,
        }
        if kind == "sensor":
            entity.update(
                accuracy_decimals=1 if unit is not None else 0,
                state_class=STATE_CLASS_MEASUREMENT,
                filters=[{"throttle": "10s"}],
            )
            if unit is not None:
                entity[CONF_UNIT_OF_MEASUREMENT] = unit
        if device_class is not None:
            entity[CONF_DEVICE_CLASS] = device_class
        if kind == "binary" and message != 0x4028:
            entity["entity_category"] = ENTITY_CATEGORY_DIAGNOSTIC
        if message == 0x4027:
            entity["icon"] = "mdi:air-filter"
        entities.append(entity)
    return entities


def _add_device_telemetry(device):
    if not isinstance(device, dict):
        return device
    address = device.get(CONF_DEVICE_ADDRESS)
    if not isinstance(address, str) or not re.fullmatch(
        r"(10|20)\.[0-9a-fA-F]{2}\.[0-9a-fA-F]{2}", address
    ):
        return device

    address = address.lower()
    if "ff" in address.split(".")[1:]:
        return device
    outdoor = address.startswith("10.")
    prefix = f"{'Outdoor' if outdoor else 'Indoor'} {address}"
    device = {**device, CONF_DEVICE_ADDRESS: address}
    custom = list(cv.ensure_list()(device.get(CONF_DEVICE_CUSTOM)))
    configured_codes = {message for key, message in NASA_BINARY_SENSORS.items() if key in device}
    configured_codes.update(message for key, message in FIXED_NASA_SENSOR_MESSAGES.items() if key in device)
    # Explicit configurations take precedence; legacy fixed bindings are not changed here.
    for entry in [*custom, *(device.get(key) for key in (*CUSTOM_SENSOR_KEYS, *FIXED_NASA_SENSOR_MESSAGES))]:
        if isinstance(entry, dict) and CONF_DEVICE_CUSTOM_MESSAGE in entry:
            try:
                configured_codes.add(cv.hex_int(entry[CONF_DEVICE_CUSTOM_MESSAGE]) & 0xFFFF)
            except cv.Invalid:
                continue  # The normal schema reports invalid entries.

    if outdoor:
        numeric_sensors = (
            (CONF_DEVICE_OUTDOOR_TEMPERATURE, "Temperature", 0x8204, ()),
            (CONF_DEVICE_OUT_CONTROL_WATTMETER_ALL_UNIT_ACCUM, "Power", 0x8413, ()),
            (
                CONF_DEVICE_OUT_CONTROL_WATTMETER_1W_1MIN_SUM,
                "Total Energy",
                0x8414,
                # Recover unsigned Wh from the signed callback before scaling to kWh.
                ({"lambda": Lambda("return (x < 0.0f ? x + 4294967296.0 : x) / 1000.0;")},),
            ),
        )
        if 0x8003 not in configured_codes:
            device.setdefault(
                CONF_DEVICE_OUT_OPERATION_HEATCOOL_TEXT,
                {
                    "name": f"{prefix} Mode",
                    CONF_FILTERS: [
                        {"lambda": Lambda(
                            "static std::string previous;\n"
                            "if (x == previous) return {};\n"
                            "previous = x;\n"
                            "return x;"
                        )}
                    ],
                },
            )
        extra_sensors = (
            (0x8238, "Compressor Frequency", "Hz"),
            (0x823D, "Fan Speed", "rpm"),
        )
        for message, label, unit in extra_sensors:
            if message not in configured_codes:
                custom.append(
                    {
                        "name": f"{prefix} {label}",
                        CONF_DEVICE_CUSTOM_MESSAGE: message,
                        CONF_UNIT_OF_MEASUREMENT: unit,
                        "accuracy_decimals": 0,
                        "state_class": STATE_CLASS_MEASUREMENT,
                        CONF_FILTERS: [{"throttle": "10s"}],
                    }
                )
    else:
        numeric_sensors = (
            (CONF_DEVICE_INDOOR_EVA_IN_TEMPERATURE, "Evaporator Inlet", 0x4205, ()),
            (CONF_DEVICE_INDOOR_EVA_OUT_TEMPERATURE, "Evaporator Outlet", 0x4206, ()),
        )
    for key, label, message, filters in numeric_sensors:
        if message not in configured_codes:
            device.setdefault(
                key,
                {
                    "name": f"{prefix} {label}",
                    CONF_FILTERS: [*filters, {"throttle": "10s"}],
                },
            )
    device[CONF_DEVICE_CUSTOM] = custom
    if entities := _service_telemetry_defaults(prefix, outdoor, configured_codes):
        device[CONF_NASA_SERVICE_TELEMETRY] = entities
    return device


def _add_telemetry_defaults(config):
    if not isinstance(config, dict) or CONF_DEVICES not in config:
        return config
    with cv.prepend_path([CONF_TELEMETRY]):
        enabled = cv.boolean(config.get(CONF_TELEMETRY, False))
    devices = cv.ensure_list()(config[CONF_DEVICES])
    for index, device in enumerate(devices):
        if isinstance(device, dict) and CONF_NASA_SERVICE_TELEMETRY in device:
            with cv.prepend_path([CONF_DEVICES, index, CONF_NASA_SERVICE_TELEMETRY]):
                raise cv.Invalid("Service telemetry is generated by telemetry: true")
    if not enabled:
        return config

    addresses = [device.get(CONF_DEVICE_ADDRESS, "").lower()
                 for device in devices if isinstance(device, dict) and isinstance(device.get(CONF_DEVICE_ADDRESS), str)]
    for index, device in enumerate(devices):
        if not isinstance(device, dict) or not isinstance(device.get(CONF_DEVICE_ADDRESS), str):
            continue
        address = device[CONF_DEVICE_ADDRESS].lower()
        if re.fullmatch(r"(10|20)\.[0-9a-f]{2}\.[0-9a-f]{2}", address) and "ff" not in address.split(".")[1:] and addresses.count(address) > 1:
            raise cv.Invalid("telemetry requires unique NASA device addresses", path=[CONF_DEVICES, index, CONF_DEVICE_ADDRESS])
    return {
        **config,
        CONF_DEVICES: [_add_device_telemetry(device) for device in devices],
    }

CONFIG_SCHEMA = cv.All((
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(Samsung_AC),
            # cv.Optional(CONF_PAUSE, default=False): cv.boolean,
            cv.Optional(CONF_LOCAL_DEVICE_ADDRESS, default="80.ff.00"): validate_local_device_address,
            cv.Optional(CONF_FLOW_CONTROL_PIN): pins.gpio_output_pin_schema,
            cv.Optional(CONF_FLOW_CONTROL_TX_DELAY_MS, default=0): cv.int_range(min=0, max=100),
            cv.Optional(CONF_DEBUG_MQTT_HOST, default=""): cv.string,
            cv.Optional(CONF_DEBUG_MQTT_PORT, default=1883): cv.int_,
            cv.Optional(CONF_DEBUG_MQTT_USERNAME, default=""): cv.string,
            cv.Optional(CONF_DEBUG_MQTT_PASSWORD, default=""): cv.string,
            cv.Optional(CONF_DEBUG_LOG_MESSAGES, default=False): cv.boolean,
            cv.Optional(CONF_DEBUG_LOG_MESSAGES_RAW, default=False): cv.boolean,
            cv.Optional(CONF_DEBUG_LOG_DIAGNOSTICS, default=False): cv.boolean,
            cv.Optional(CONF_TELEMETRY, default=False): cv.boolean,
            cv.Optional(CONF_NON_NASA_KEEPALIVE, default=False): cv.boolean,
            cv.Optional(CONF_NON_NASA_POWER_SOURCE, default="auto"): cv.enum(
                NON_NASA_POWER_SOURCES, lower=True
            ),
            cv.Optional(CONF_NON_NASA_POWER_SPLIT, default="none"): cv.enum(
                NON_NASA_POWER_SPLITS, lower=True
            ),
            # A voltage in V, or "auto" to estimate it from the DC link voltage of the inverter
            cv.Optional(CONF_NON_NASA_MAINS_VOLTAGE, default=230.0): cv.Any(
                cv.one_of("auto", lower=True),
                cv.float_range(min=80.0, max=280.0),
            ),
            cv.Optional(CONF_NON_NASA_ENERGY_COUNTER, default=False): cv.boolean,
            cv.Optional(CONF_NON_NASA_TX_DELAY_MS, default=0): cv.int_range(
                min=0, max=1000
            ),
            cv.Optional(CONF_DEBUG_LOG_UNDEFINED_MESSAGES, default=False): cv.boolean,
            cv.Optional(CONF_CAPABILITIES): CAPABILITIES_SCHEMA,
            cv.Optional(CONF_DEBUG_LOG_MESSAGES_ON_CHANGE, default=False): cv.boolean,
            cv.Required(CONF_DEVICES): cv.ensure_list(DEVICE_SCHEMA),
        }
    )
    .extend(uart.UART_DEVICE_SCHEMA)
    .extend(cv.polling_component_schema("30s"))
), validate_local_address_conflicts)
CONFIG_SCHEMA = cv.All(_add_telemetry_defaults, CONFIG_SCHEMA)


def validate_external_devices(config):
    devices = config[CONF_DEVICES]
    external = [d for d in devices if "external_room_temperature" in d]
    if external and config.get(CONF_LOCAL_DEVICE_ADDRESS, "80.ff.00") != "80.ff.00":
        raise cv.Invalid("experimental external temperature requires the default device_address (80.ff.00)")
    # Reject direct feedback through any configured unit or injection diagnostic.
    outputs = [d[CONF_DEVICE_ROOM_TEMPERATURE][CONF_ID] for d in devices if CONF_DEVICE_ROOM_TEMPERATURE in d]
    for device in external:
        ext = device["external_room_temperature"]
        outputs.extend(ext[key][CONF_ID] for key in ("input_temperature", "sent_temperature", "reported_temperature", "external_reported_temperature", "thermo_demand", "failures") if key in ext)
    for device in external:
        if device["external_room_temperature"]["sensor"] in outputs:
            raise cv.Invalid("external source cannot feed back a bus temperature or injection diagnostic")
        if sum(d[CONF_DEVICE_ADDRESS].lower() == device[CONF_DEVICE_ADDRESS] for d in devices) != 1:
            raise cv.Invalid("external temperature requires a unique indoor device address")
    return config


CONFIG_SCHEMA = cv.All(CONFIG_SCHEMA, validate_external_devices)


async def to_code(config):
    # For Debug_MQTT
    if CORE.is_esp8266 or CORE.is_libretiny:
        cg.add_library("heman/AsyncMqttClient-esphome", "2.0.0")

    var = cg.new_Pvariable(config[CONF_ID])
    if CONF_FLOW_CONTROL_PIN in config:
        pin = await gpio_pin_expression(config[CONF_FLOW_CONTROL_PIN])
        cg.add(var.set_flow_control_pin(pin))

    for device_index, device in enumerate(config[CONF_DEVICES]):
        var_dev = cg.new_Pvariable(
            device[CONF_DEVICE_ID], device[CONF_DEVICE_ADDRESS], var
        )

        # setup capabilities
        capabilities = device.get(CONF_CAPABILITIES, config.get(CONF_CAPABILITIES, {}))

        cg.add(
            var_dev.set_supports_fan_modes(
                capabilities.get(CONF_CAPABILITIES_FAN_MODES, True)
            )
        )

        cg.add(
            var_dev.set_supports_turbo_mode(
                capabilities.get(CONF_CAPABILITIES_TURBO_MODE, True)
            )
        )

        cg.add(
            var_dev.set_fan_mode_medium(
                capabilities.get(CONF_CAPABILITIES_FAN_MODE_MEDIUM, False)
            )
        )

        cg.add(
            var_dev.set_hvac_action(
                capabilities.get(CONF_CAPABILITIES_HVAC_ACTION, False)
            )
        )

        cg.add(
            var_dev.set_defrosting_action(
                capabilities.get(CONF_CAPABILITIES_DEFROSTING_ACTION, False)
            )
        )

        if CONF_CAPABILITIES_VERTICAL_SWING in capabilities:
            cg.add(
                var_dev.set_supports_vertical_swing(
                    capabilities[CONF_CAPABILITIES_VERTICAL_SWING]
                )
            )

        if CONF_CAPABILITIES_HORIZONTAL_SWING in capabilities:
            cg.add(
                var_dev.set_supports_horizontal_swing(
                    capabilities[CONF_CAPABILITIES_HORIZONTAL_SWING]
                )
            )

        none_added = False
        custom_presets = []
        presets = capabilities.get(CONF_PRESETS, {})

        for preset, preset_info in PRESETS.items():
            preset_conf = presets.get(preset, None)

            if isinstance(preset_conf, bool) and preset_conf:
                preset_name = preset_info["displayName"]
                preset_value = preset_info["value"]
            elif isinstance(preset_conf, dict) and preset_conf.get(
                CONF_PRESET_ENABLED, False
            ):
                preset_name = preset_conf.get(CONF_PRESET_NAME, preset_info["displayName"])
                preset_value = preset_conf.get(CONF_PRESET_VALUE, preset_info["value"])
            else:
                continue

            if not none_added:
                none_added = True
                cg.add(var_dev.add_alt_mode("None", 0))
            cg.add(var_dev.add_alt_mode(preset_name, preset_value))
            if preset in REPORTED_PRESETS:
                # Non-NASA units report these presets without a value of their own
                cg.add(
                    var_dev.set_reported_preset_value(
                        REPORTED_PRESETS[preset], preset_value
                    )
                )
            if isinstance(preset_conf, dict) and preset_conf.get(
                CONF_PRESET_WIRED_CONTROLLER, False
            ):
                cg.add(var_dev.set_sleep_wired_controller(preset_value))
            # Match C++ standard presets without folding non-ASCII custom names.
            if not preset_name.isascii() or preset_name.upper() not in climate.CLIMATE_PRESETS:
                custom_presets.append(preset_name)

        #        if CONF_CAPABILITIES in device and CONF_ALT_MODES in device[CONF_CAPABILITIES]:
        #            cg.add(var_dev.add_alt_mode("None", 0))
        #            for alt in device[CONF_CAPABILITIES][CONF_ALT_MODES]:
        #                cg.add(var_dev.add_alt_mode(alt[CONF_ALT_MODE_NAME], alt[CONF_ALT_MODE_VALUE]))
        #        elif CONF_CAPABILITIES in config and CONF_ALT_MODES in config[CONF_CAPABILITIES]:
        #            cg.add(var_dev.add_alt_mode("None", 0))
        #            for alt in config[CONF_CAPABILITIES][CONF_ALT_MODES]:
        #                cg.add(var_dev.add_alt_mode(alt[CONF_ALT_MODE_NAME], alt[CONF_ALT_MODE_VALUE]))

        if "external_room_temperature" in device:
            ext = device["external_room_temperature"]
            source = await cg.get_variable(ext["sensor"])
            controller = await switch.new_switch(ext["enable_switch"])
            cg.add(controller.configure(var, device[CONF_DEVICE_ADDRESS], ext["source_address"], source))
            cg.add(controller.set_timing(*(ext[key].total_milliseconds for key in (
                "update_interval", "max_age", "observe_for", "response_timeout", "verification_timeout"
            ))))
            cg.add(controller.set_limits(*(ext[key] for key in ("minimum", "maximum", "max_step", "tolerance"))))
            cg.add(controller.set_logging(ext["debug"], ext["debug_raw"]))
            cg.add(controller.set_release_on_stop(ext["experimental_release_on_stop"]))
            cg.add(controller.set_release_retry(ext["experimental_release_retry"]))
            cg.add(controller.set_verify_reported_4203(ext["experimental_verify_reported_4203"], ext["acknowledge_unverified_control"]))
            for key, method in (("input_temperature", "set_input_sensor"), ("sent_temperature", "set_sent_sensor"),
                                ("reported_temperature", "set_reported_sensor"), ("external_reported_temperature", "set_external_reported_sensor"),
                                ("thermo_demand", "set_thermo_demand_sensor"), ("failures", "set_failures_sensor")):
                if key in ext:
                    entity = await sensor.new_sensor(ext[key])
                    cg.add(getattr(controller, method)(entity))
            for key, method in (("fresh", "set_fresh_sensor"), ("reported_match", "set_match_sensor"),
                                ("external_reported_match", "set_external_match_sensor")):
                if key in ext:
                    entity = await binary_sensor.new_binary_sensor(ext[key])
                    cg.add(getattr(controller, method)(entity))
            if "status" in ext:
                entity = await text_sensor.new_text_sensor(ext["status"])
                cg.add(controller.set_status_sensor(entity))
            await cg.register_component(controller, ext["enable_switch"])

        # Mapping of config keys to their corresponding methods and types
        if CONF_DEVICE_DISPLAY_LIGHT in device:
            display_conf = device[CONF_DEVICE_DISPLAY_LIGHT]
            display = await switch.new_switch(display_conf)
            if CONF_DISPLAY_STATE_VALID in display_conf:
                valid = await binary_sensor.new_binary_sensor(display_conf[CONF_DISPLAY_STATE_VALID])
                cg.add(display.set_state_valid_sensor(valid))
            cg.add(var_dev.set_display_light_switch(display))
            if CONF_DISPLAY_REFRESH in display_conf:
                refresh = await button.new_button(display_conf[CONF_DISPLAY_REFRESH])
                cg.add(var_dev.set_display_light_refresh_button(refresh))

        device_actions = {
            CONF_DEVICE_POWER: (switch.new_switch, var_dev.set_power_switch),
            CONF_DEVICE_AUTOMATIC_CLEANING: (
                switch.new_switch,
                var_dev.set_automatic_cleaning_switch,
            ),
            CONF_DEVICE_SILENCE_MODE: (
                switch.new_switch,
                var_dev.set_silence_mode_switch,
            ),
            CONF_DEVICE_FILTER_RESET: (
                button.new_button,
                var_dev.set_filter_reset_button,
            ),
            CONF_DEVICE_WATER_HEATER_POWER: (
                switch.new_switch,
                var_dev.set_water_heater_power_switch,
            ),
            CONF_DEVICE_ROOM_TEMPERATURE: (
                sensor.new_sensor,
                var_dev.set_room_temperature_sensor,
            ),
            CONF_DEVICE_OUTDOOR_TEMPERATURE: (
                sensor.new_sensor,
                var_dev.set_outdoor_temperature_sensor,
            ),
            CONF_DEVICE_INDOOR_EVA_IN_TEMPERATURE: (
                sensor.new_sensor,
                var_dev.set_indoor_eva_in_temperature_sensor,
            ),
            CONF_DEVICE_INDOOR_EVA_OUT_TEMPERATURE: (
                sensor.new_sensor,
                var_dev.set_indoor_eva_out_temperature_sensor,
            ),
            CONF_DEVICE_ERROR_CODE: (sensor.new_sensor, var_dev.set_error_code_sensor),
            CONF_DEVICE_OUT_CONTROL_WATTMETER_ALL_UNIT_ACCUM: (
                sensor.new_sensor,
                var_dev.set_outdoor_instantaneous_power_sensor,
            ),
            CONF_DEVICE_OUT_CONTROL_WATTMETER_1W_1MIN_SUM: (
                sensor.new_sensor,
                var_dev.set_outdoor_cumulative_energy_sensor,
            ),
            CONF_DEVICE_OUT_SENSOR_CT1: (
                sensor.new_sensor,
                var_dev.set_outdoor_current_sensor,
            ),
            CONF_DEVICE_OUT_SENSOR_VOLTAGE: (
                sensor.new_sensor,
                var_dev.set_outdoor_voltage_sensor,
            ),
            CONF_DEVICE_OUT_OPERATION_ODU_MODE_TEXT: (
                text_sensor.new_text_sensor,
                var_dev.set_outdoor_operation_odu_mode_text_sensor,
            ),
            CONF_DEVICE_OUT_OPERATION_HEATCOOL_TEXT: (
                text_sensor.new_text_sensor,
                var_dev.set_outdoor_operation_heatcool_text_sensor,
            ),
        }

        # Iterate over the actions
        for key, (action, method) in device_actions.items():
            if key in device:
                conf = device[key]
                sens = await action(conf)
                cg.add(method(sens))

        if CONF_DEVICE_ROOM_TEMPERATURE_OFFSET in device:
            cg.add(
                var_dev.set_room_temperature_offset(
                    device[CONF_DEVICE_ROOM_TEMPERATURE_OFFSET]
                )
            )

        if CONF_DEVICE_WATER_TARGET_TEMPERATURE in device:
            conf = device[CONF_DEVICE_WATER_TARGET_TEMPERATURE]
            conf[CONF_UNIT_OF_MEASUREMENT] = UNIT_CELSIUS
            conf[CONF_DEVICE_CLASS] = DEVICE_CLASS_TEMPERATURE
            num = await number.new_number(
                conf, min_value=30.0, max_value=70.0, step=0.5
            )
            cg.add(var_dev.set_target_water_temperature_number(num))

        if CONF_DEVICE_TARGET_TEMPERATURE in device:
            conf = device[CONF_DEVICE_TARGET_TEMPERATURE]
            conf[CONF_UNIT_OF_MEASUREMENT] = UNIT_CELSIUS
            conf[CONF_DEVICE_CLASS] = DEVICE_CLASS_TEMPERATURE
            num = await number.new_number(
                conf, min_value=16.0, max_value=30.0, step=1.0
            )
            cg.add(var_dev.set_target_temperature_number(num))

        if CONF_DEVICE_WATER_OUTLET_TARGET in device:
            conf = device[CONF_DEVICE_WATER_OUTLET_TARGET]
            conf[CONF_UNIT_OF_MEASUREMENT] = UNIT_CELSIUS
            conf[CONF_DEVICE_CLASS] = DEVICE_CLASS_TEMPERATURE
            num = await number.new_number(
                conf, min_value=15.0, max_value=55.0, step=0.1
            )
            cg.add(var_dev.set_water_outlet_target_number(num))

        if CONF_DEVICE_MODE in device:
            conf = device[CONF_DEVICE_MODE]
            values = ["Auto", "Cool", "Dry", "Fan", "Heat"]
            sel = await select.new_select(conf, options=values)
            cg.add(var_dev.set_mode_select(sel))

        if CONF_DEVICE_WATER_HEATER_MODE in device:
            conf = device[CONF_DEVICE_WATER_HEATER_MODE]
            values = ["Eco", "Standard", "Power", "Force"]
            sel = await select.new_select(conf, options=values)
            cg.add(var_dev.set_water_heater_mode_select(sel))

        if CONF_DEVICE_CLIMATE in device:
            conf = device[CONF_DEVICE_CLIMATE]
            var_cli = cg.new_Pvariable(conf[CONF_ID])
            cg.add(var_dev.set_climate(var_cli))

            # Configure once before registration/discovery. Generated string literals
            # keep the entity's custom mode pointers valid for its entire lifetime.
            custom_fan_modes = []
            if capabilities.get(CONF_CAPABILITIES_FAN_MODES, True) and capabilities.get(
                CONF_CAPABILITIES_TURBO_MODE, True
            ):
                custom_fan_modes.append("Turbo")
            cg.add(var_cli.set_supported_custom_fan_modes(custom_fan_modes))
            cg.add(var_cli.set_supported_custom_presets(custom_presets))
            await climate.register_climate(var_cli, conf)

            # Optional UI mapping: expose Samsung Auto as HA Heat/Cool
            cg.add(
                var_dev.set_map_auto_to_heat_cool(
                    device.get(CONF_MAP_AUTO_TO_HEAT_COOL, False)
                )
            )

        for key, message in NASA_BINARY_SENSORS.items():
            if key in device:
                sens = await binary_sensor.new_binary_sensor(device[key])
                cg.add(var_dev.add_custom_binary_sensor(message, sens))

        if CONF_DEVICE_CUSTOM in device:
            for cust_sens in device[CONF_DEVICE_CUSTOM]:
                custom_type = cust_sens.get(CONF_DEVICE_CUSTOM_TYPE, "sensor")

                if custom_type == "binary":
                    sens = await binary_sensor.new_binary_sensor(cust_sens)
                    cg.add(
                        var_dev.add_custom_binary_sensor(
                            cust_sens[CONF_DEVICE_CUSTOM_MESSAGE], sens
                        )
                    )
                else:
                    sens = await sensor.new_sensor(cust_sens)
                    cg.add(
                        var_dev.add_custom_sensor(
                            cust_sens[CONF_DEVICE_CUSTOM_MESSAGE], sens
                        )
                    )

        for key in CUSTOM_SENSOR_KEYS:
            if key in device:
                conf = device[key]
                # combine raw filters with any user-defined filters
                conf_copy = conf.copy()
                conf_copy[CONF_FILTERS] = (
                    conf[CONF_DEVICE_CUSTOM_RAW_FILTERS]
                    if CONF_DEVICE_CUSTOM_RAW_FILTERS in conf
                    else []
                ) + (conf[CONF_FILTERS] if CONF_FILTERS in conf else [])
                sens = await sensor.new_sensor(conf_copy)
                cg.add(
                    var_dev.add_custom_sensor(conf[CONF_DEVICE_CUSTOM_MESSAGE], sens)
                )

        service_bindings = {
            "sensor": (sensor.new_sensor, var_dev.add_nasa_service_sensor),
            "binary": (binary_sensor.new_binary_sensor, var_dev.add_nasa_service_binary_sensor),
            "text": (text_sensor.new_text_sensor, var_dev.add_nasa_service_text_sensor),
        }
        for entry in device.get(CONF_NASA_SERVICE_TELEMETRY, []):
            create_entity, bind = service_bindings[entry[CONF_DEVICE_CUSTOM_TYPE]]
            entity = await create_entity(entry)
            cg.add(bind(entry[CONF_DEVICE_CUSTOM_MESSAGE], entity))

        cg.add(var.register_device(var_dev))

    # If debug MQTT is enabled on ESP32, we need ESP-IDF's mqtt component.
    # Up to ESP-IDF 5 it is built in, but ESPHome may exclude it by default to reduce compile time,
    # so re-enable it only when needed. ESP-IDF 6 moved it to an external component.
    if CORE.is_esp32 and config[CONF_DEBUG_MQTT_HOST]:
        cg.add_define("SAMSUNG_AC_DEBUG_MQTT")
        try:
            from esphome.components.esp32 import idf_version

            mqtt_is_external = idf_version() >= cv.Version(6, 0, 0)
        except Exception:
            mqtt_is_external = False

        if mqtt_is_external:
            from esphome.components.esp32 import add_idf_component

            add_idf_component(name="espressif/mqtt", ref="1.0.0")
            # esp-mqtt links esp_tls even for plain MQTT
            from esphome.components.esp32 import request_tls

            request_tls()
        else:
            try:
                from esphome.components.esp32 import include_builtin_idf_component

                include_builtin_idf_component("mqtt")
            except Exception:
                try:
                    from esphome.components.esp32 import include_idf_component

                    include_idf_component("mqtt")
                except Exception:
                    from esphome.components.esp32 import add_idf_component

                    add_idf_component("mqtt")

    cg.add(
        var.set_debug_mqtt(
            config[CONF_DEBUG_MQTT_HOST],
            config[CONF_DEBUG_MQTT_PORT],
            config[CONF_DEBUG_MQTT_USERNAME],
            config[CONF_DEBUG_MQTT_PASSWORD],
        )
    )

    # Mapping of config keys to their corresponding methods
    config_actions = {
        CONF_LOCAL_DEVICE_ADDRESS: var.set_device_address,
        CONF_DEBUG_LOG_MESSAGES: var.set_debug_log_messages,
        CONF_DEBUG_LOG_MESSAGES_RAW: var.set_debug_log_messages_raw,
        CONF_DEBUG_LOG_DIAGNOSTICS: var.set_debug_log_diagnostics,
        CONF_TELEMETRY: var.set_nasa_service_telemetry_enabled,
        CONF_NON_NASA_KEEPALIVE: var.set_non_nasa_keepalive,
        CONF_NON_NASA_POWER_SOURCE: var.set_non_nasa_power_source,
        CONF_NON_NASA_POWER_SPLIT: var.set_non_nasa_power_split,
        CONF_NON_NASA_MAINS_VOLTAGE: var.set_non_nasa_mains_voltage,
        CONF_NON_NASA_ENERGY_COUNTER: var.set_non_nasa_energy_counter,
        CONF_NON_NASA_TX_DELAY_MS: var.set_non_nasa_tx_delay_ms,
        CONF_FLOW_CONTROL_TX_DELAY_MS: var.set_flow_control_tx_delay_ms,
        CONF_DEBUG_LOG_UNDEFINED_MESSAGES: var.set_debug_log_undefined_messages,
        CONF_DEBUG_LOG_MESSAGES_ON_CHANGE: var.set_debug_log_messages_on_change,
    }

    # Iterate over the actions
    for key, method in config_actions.items():
        if key in config:
            if key == CONF_NON_NASA_MAINS_VOLTAGE and config[key] == "auto":
                cg.add(var.set_non_nasa_mains_voltage_auto(True))
                continue
            cg.add(method(config[key]))

    await cg.register_component(var, config)
    await uart.register_uart_device(var, config)
