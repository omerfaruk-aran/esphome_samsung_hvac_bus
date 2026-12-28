"""Validate flow-control transmit delay configuration and code generation."""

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


class FlowControlTxDelayTest(unittest.IsolatedAsyncioTestCase):
    def setUp(self):
        CORE.reset()

    def test_schema_default_and_explicit_values(self):
        for value in (None, 0, 2, 4294967):
            with self.subTest(value=value):
                config = {"devices": []}
                if value is not None:
                    config["flow_control_tx_delay_ms"] = value
                validated = COMPONENT.CONFIG_SCHEMA(config)
                self.assertEqual(validated["flow_control_tx_delay_ms"], value or 0)

    def test_schema_rejects_out_of_range(self):
        for value in (-1, 4294968):
            with self.subTest(value=value), self.assertRaises(cv.Invalid):
                COMPONENT.CONFIG_SCHEMA({"devices": [], "flow_control_tx_delay_ms": value})

    async def test_codegen_passes_delay_to_component(self):
        class Entity:
            def __getattr__(self, method):
                return lambda *args: (method, args)

        config = COMPONENT.CONFIG_SCHEMA({"devices": [], "flow_control_tx_delay_ms": 2})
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
        self.assertIn(("set_flow_control_tx_delay_ms", (2,)), events)


if __name__ == "__main__":
    unittest.main()
