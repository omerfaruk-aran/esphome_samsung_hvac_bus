"""Ensure arbitrary NASA switches cannot override built-in controls."""
import importlib.util
from pathlib import Path
import unittest

import esphome.config_validation as cv
from esphome.core import CORE

ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location(
    "samsung_ac_custom_switch", ROOT / "components/samsung_ac/__init__.py"
)
COMPONENT = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(COMPONENT)


def switch(message=0x406D, name="Outing Mode", **kwargs):
    return {"name": name, "message": message, **kwargs}


def validate_device(config):
    CORE.reset()
    return COMPONENT.DEVICE_SCHEMA(config)


class CustomSwitchSchemaTest(unittest.TestCase):
    def test_valid_nasa_binary_enum(self):
        config = validate_device(
            {"address": "20.0A.01", "custom_switch": [switch()],
             "custom_sensor": [{"name": "Outing status", "message": 0x406D, "type": "binary"}]}
        )
        self.assertEqual(config["address"], "20.0a.01")
        self.assertEqual(config["custom_switch"][0]["message"], 0x406D)
        self.assertEqual(config["custom_switch"][0]["restore_mode"], "DISABLED")

    def test_absent_or_empty_keeps_legacy_config(self):
        for address in ("00", "20.00.00"):
            with self.subTest(address=address):
                self.assertEqual(validate_device({"address": address})["custom_switch"], [])
                self.assertEqual(validate_device({"address": address, "custom_switch": []})["custom_switch"], [])

    def test_reject_not_unicast_nasa(self):
        for address in ("00", "c8", "20.gg.00", "20.00", "20.00.001", "b0.00.ff", "20.00.ff", "20.ff.01", "ff.ff.ff", "10.00.00", "62.00.01"):
            with self.subTest(address=address), self.assertRaises(cv.Invalid):
                validate_device({"address": address, "custom_switch": [switch()]})

    def test_reject_bad_message_types_and_builtin_codes(self):
        for message in (False, True, -1, 0, 0x10000, 0x4201, 0x4411, 0x461E, 0x4000, 0x4016, 0x406E, 0x4098, 0x40D6, 0x8003):
            with self.subTest(message=message), self.assertRaises(cv.Invalid):
                validate_device({"address": "20.00.00", "custom_switch": [switch(message)]})

    def test_reject_duplicate_switch_message(self):
        with self.assertRaises(cv.Invalid):
            validate_device(
                {"address": "20.00.00", "custom_switch": [switch(), switch(name="Other")]}
            )

    def test_reject_duplicate_device_address_and_allow_same_message_on_other_device(self):
        a = {"address": "20.00.00", "custom_switch": [switch()]}
        b = {"address": "20.00.01", "custom_switch": [switch(name="Other")]}
        self.assertEqual(COMPONENT.validate_local_address_conflicts({"devices": [a, b], "device_address": "80.ff.00"})["devices"], [a, b])
        with self.assertRaises(cv.Invalid):
            COMPONENT.validate_local_address_conflicts({"devices": [a, {"address": "20.00.00"}], "device_address": "80.ff.00"})

    def test_no_inversion_or_restore(self):
        for kwargs in ({"inverted": True}, {"restore_mode": "ALWAYS_ON"}):
            with self.subTest(kwargs=kwargs), self.assertRaises(cv.Invalid):
                validate_device({"address": "20.00.00", "custom_switch": [switch(**kwargs)]})


if __name__ == "__main__":
    unittest.main()
