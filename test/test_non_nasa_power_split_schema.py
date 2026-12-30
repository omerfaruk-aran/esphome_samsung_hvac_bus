"""Validate Non-NASA power-split options and the documented energy integration."""

from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest

import yaml


ROOT = Path(__file__).resolve().parents[1]


class PowerSplitSchemaTest(unittest.TestCase):
    def setUp(self):
        self.workspace = Path(self.enterContext(TemporaryDirectory(prefix="power-split-")))

    def run_esphome(self, command, mode=None, framework="arduino", with_integration=False):
        samsung = {"devices": [{"address": "c8"}, {"address": "00"}, {"address": "01"}]}
        if mode is not None:
            samsung["non_nasa_power_split"] = mode
        config = {
            "esphome": {"name": "power-split-test", "build_path": str(self.workspace / "build")},
            "esp32": {"board": "m5stack-atom", "framework": {"type": framework}},
            "external_components": [{"source": {"type": "local", "path": str(ROOT / "components")}}],
            "uart": {"tx_pin": 19, "rx_pin": 22, "baud_rate": 9600, "parity": "EVEN"},
            "samsung_ac": samsung,
        }
        if with_integration:
            samsung["devices"][1]["custom_sensor"] = [
                {"id": "estimated_power", "name": "Kitchen estimated power", "message": 0xFFF0,
                 "device_class": "power", "state_class": "measurement", "unit_of_measurement": "W"}
            ]
            config["sensor"] = [
                {"platform": "integration", "name": "Kitchen estimated energy",
                 "sensor": "estimated_power", "time_unit": "h", "unit_of_measurement": "Wh"}
            ]
        path = self.workspace / "config.yaml"
        path.write_text(yaml.safe_dump(config), encoding="utf-8")
        return subprocess.run([sys.executable, "-m", "esphome", *command, str(path)],
                              cwd=self.workspace, capture_output=True, text=True, timeout=120)

    def test_default_and_supported_options(self):
        for mode in (None, "none", "capacity", "valve", "heat"):
            with self.subTest(mode=mode):
                result = self.run_esphome(["config"], mode)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                self.assertIn("non_nasa_power_split: " + (mode or "none"), result.stdout)
                self.assertNotIn("Kitchen estimated power", result.stdout)

    def test_invalid_option(self):
        result = self.run_esphome(["config"], "invalid")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("non_nasa_power_split", result.stdout + result.stderr)

    def test_documented_sensor_codegen(self):
        for framework in ("arduino", "esp-idf"):
            with self.subTest(framework=framework):
                result = self.run_esphome(["compile", "--only-generate"], "capacity", framework, True)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                cpp = (self.workspace / "build" / "src" / "main.cpp").read_text()
                self.assertIn("set_non_nasa_power_split", cpp)
                self.assertIn("NonNasaPowerSplit::Capacity", cpp)
                self.assertIn("estimated_power", cpp)


if __name__ == "__main__":
    unittest.main()
