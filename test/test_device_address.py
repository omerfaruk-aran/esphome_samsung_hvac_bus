"""Validate the component's configurable NASA address."""

import importlib.util
from pathlib import Path
from types import SimpleNamespace
import unittest
from unittest.mock import AsyncMock, patch

import esphome.config_validation as cv
from esphome.core import CORE


ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location(
    "samsung_ac_component", ROOT / "components/samsung_ac/__init__.py"
)
COMPONENT = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(COMPONENT)


class DeviceAddressTest(unittest.IsolatedAsyncioTestCase):
    def setUp(self):
        CORE.reset()

    def test_default_and_configured_address(self):
        self.assertEqual(
            COMPONENT.CONFIG_SCHEMA({"devices": []})["device_address"], "80.ff.00"
        )
        self.assertEqual(
            COMPONENT.CONFIG_SCHEMA(
                {"devices": [], "device_address": "62.00.FE"}
            )["device_address"],
            "62.00.fe",
        )

    def test_invalid_addresses(self):
        for value in ("62.00", "62.00.fff", "62.00.gg", "62-00-fe", "", " 62.00.fe", "20.00.00", "10.00.00", "b0.00.ff", "ff.ff.ff", "01.00.00"):
            with self.subTest(value=value), self.assertRaises(cv.Invalid):
                COMPONENT.CONFIG_SCHEMA({"devices": [], "device_address": value})

    def test_configured_device_collision(self):
        for address in ("62.00.fe", "62.00.FE"):
            with self.subTest(address=address), self.assertRaisesRegex(cv.Invalid, "must not match"):
                COMPONENT.CONFIG_SCHEMA({"devices": [{"address": address}], "device_address": "62.00.fe"})

    async def test_codegen_passes_configured_address(self):
        class Entity:
            def __getattr__(self, method):
                return lambda *args: (method, args)

        config = COMPONENT.CONFIG_SCHEMA({"devices": [], "device_address": "62.00.fe"})
        events = []
        with (
            patch.object(COMPONENT, "CORE", SimpleNamespace(
                is_esp8266=False, is_libretiny=False, is_esp32=False
            )),
            patch.object(COMPONENT.cg, "new_Pvariable", return_value=Entity()),
            patch.object(COMPONENT.cg, "add", side_effect=events.append),
            patch.object(COMPONENT.cg, "register_component", new=AsyncMock()),
            patch.object(COMPONENT.uart, "register_uart_device", new=AsyncMock()),
        ):
            await COMPONENT.to_code(config)
        self.assertIn(("set_device_address", ("62.00.fe",)), events)


if __name__ == "__main__":
    unittest.main()
