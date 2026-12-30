# Andreas's HA history exports (PR #406)

Source: [Andreas's report and four CSV attachments](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/pull/406#issuecomment-8235632748). The original CSV contents are preserved without modification.

The four files contain 4,002 state-history rows for two indoor units, 20.00.00 and 20.00.01, covering December 1 and December 27–30, 2026 (UTC). Fields include the sent external temperature, the reported 0x4203 and 0x4204 values, heating state, power, setpoint, and 0x4028 thermostat demand. The source experiment included an external-temperature adjustment; it is not a calibrated room-temperature or control-loop test.

`test/test_external_temperature_csv.py` collapses coincident timestamps to the last recorded state, weights each interval by its duration, and excludes power-off, non-heating or incomplete observations. Over approximately 257.25 combined device-hours, reported 0x4203 matches the sent value within 0.5 K for at least 99.97% of each file, whereas 0x4204 never does. A fixed 3 K difference is not reliable during active demand.

`test/main_test_external_temperature.cpp` also exercises selected observations with **synthetic** CRC-valid NASA packets to test the controller, including rejection under the default strict policy. These exports contain no packet numbers, destinations, response types or transaction timing. Neither the offline snapshots nor the time-weighted statistics establish correlated responses, source selection, physical control, compressor state or internal-sensor restoration.
