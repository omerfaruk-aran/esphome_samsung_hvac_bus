"""Regression of Andreas's original HA state histories, not NASA packet captures."""
import csv
from collections import defaultdict
from datetime import datetime
from decimal import Decimal, InvalidOperation
from pathlib import Path
import unittest

FIXTURES = Path(__file__).parent / "fixtures" / "external_temperature" / "andreas"
HALF_K = Decimal("0.5")


def summarize(filename):
    with (FIXTURES / filename).open(newline="", encoding="utf-8-sig") as source:
        rows = list(csv.DictReader(source))
    # Multiple HA entities can change at the same instant. Retain final state.
    snapshots = {}
    for row in rows:
        stamp = datetime.fromisoformat(row["time_utc"].replace("Z", "+00:00"))
        snapshots[stamp] = row
    ordered = sorted(snapshots.items())
    totals = defaultdict(float)
    for (start, row), (end, _) in zip(ordered, ordered[1:]):
        if row["mode"] != "heat" or row["power"] != "on" or row["thermo_4028"] not in ("on", "off"):
            continue
        if not all(row[key] for key in ("sent_4203", "reported_4203", "reported_4204")):
            continue
        try:
            sent, external, modified = (Decimal(row[key]) for key in
                                        ("sent_4203", "reported_4203", "reported_4204"))
        except InvalidOperation:
            continue
        if not all(value.is_finite() for value in (sent, external, modified)):
            continue
        duration = (end - start).total_seconds()
        state = row["thermo_4028"]
        totals["valid"] += duration
        totals[state] += duration
        if abs(external - sent) <= HALF_K:
            totals["external_match"] += duration
        if abs(modified - sent) <= HALF_K:
            totals["modified_match"] += duration
        if abs((sent - modified) - Decimal(3)) <= HALF_K:
            totals[state + "_offset3_match"] += duration
    return len(rows), totals


class AndreasExternalTemperatureHistoryTest(unittest.TestCase):
    def test_complete_history_and_reported_temperature_distinction(self):
        expected = {
            "off_period_20.00.00.csv": 628,
            "off_period_20.00.01.csv": 599,
            "recent_20.00.00.csv": 1542,
            "recent_20.00.01.csv": 1233,
        }
        hours = 0
        for filename, row_count in expected.items():
            with self.subTest(file=filename):
                count, stats = summarize(filename)
                self.assertEqual(count, row_count)
                self.assertGreater(stats["valid"], 0)
                hours += stats["valid"] / 3600
                self.assertGreaterEqual(stats["external_match"] / stats["valid"], 0.9997)
                self.assertEqual(stats["modified_match"], 0)
        self.assertAlmostEqual(hours, 257.246, places=2)

    def test_fixed_three_kelvin_offset_is_not_a_reliable_gate(self):
        for unit, off, on in (("00", 0.9286, 0.6363), ("01", 0.9938, 0.2480)):
            with self.subTest(unit=unit):
                _, stats = summarize(f"recent_20.00.{unit}.csv")
                self.assertAlmostEqual(stats["off_offset3_match"] / stats["off"], off, places=3)
                self.assertAlmostEqual(stats["on_offset3_match"] / stats["on"], on, places=3)


if __name__ == "__main__":
    unittest.main()
