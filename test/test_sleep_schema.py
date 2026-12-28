"""Validate the optional wired controller Sleep preset schema."""

import importlib.util
from pathlib import Path
import unittest

import esphome.config_validation as cv

ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location(
    "samsung_ac_component", ROOT / "components/samsung_ac/__init__.py"
)
COMPONENT = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(COMPONENT)


def sleep_config(sleep):
    return COMPONENT.DEVICE_SCHEMA(
        {"address": "20.00.02", "capabilities": {"presets": {"sleep": sleep}}}
    )["capabilities"]["presets"]["sleep"]


class SleepSchemaTest(unittest.TestCase):
    def test_wired_controller_sleep(self):
        config = sleep_config({"enabled": True, "wired_controller": True})
        self.assertTrue(config["wired_controller"])
        self.assertEqual(config["value"], 1)

    def test_wired_controller_sleep_rejects_other_values(self):
        with self.assertRaises(cv.Invalid):
            sleep_config({"enabled": True, "wired_controller": True, "value": 5})

    def test_custom_value_without_wired_controller(self):
        config = sleep_config({"enabled": True, "value": 5})
        self.assertEqual(config["value"], 5)
        self.assertFalse(config["wired_controller"])


if __name__ == "__main__":
    unittest.main()
