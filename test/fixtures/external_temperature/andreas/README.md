# Andreas's HA history exports (PR #406)

Source: [Andreas's report and four CSV attachments](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/pull/406#issuecomment-8235632748). The original CSV contents are preserved without modification.

The four files contain 4,002 state-history rows for two indoor units, 20.00.00 and 20.00.01, covering December 1 and December 27–30, 2026 (UTC). Fields include the sent external temperature, the reported 0x4203 and 0x4204 values, heating state, power, setpoint, and 0x4028 thermostat demand. The source experiment included an external-temperature adjustment; it is not a calibrated room-temperature or control-loop test.

`test/test_external_temperature_csv.py` collapses coincident timestamps to the last recorded state, weights each interval by its duration, and excludes power-off, non-heating or incomplete observations. Over approximately 257.25 combined device-hours, reported 0x4203 matches the sent value within 0.5 K for at least 99.97% of each file, whereas 0x4204 never does. A fixed 3 K difference is not reliable during active demand.

`test/main_test_external_temperature.cpp` also exercises selected observations with **synthetic** CRC-valid NASA packets to test the controller, including rejection under the default strict policy. These exports contain no packet numbers, destinations, response types or transaction timing. Neither the offline snapshots nor the time-weighted statistics establish correlated responses, source selection, physical control, compressor state or internal-sensor restoration.


## January 1, 2027 release excerpts

Source: [Andreas’s follow-up on PR #406](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/pull/406#issuecomment-8290936146).
These two snippets (20.00.00 and the third test on 20.00.01, heating) contain all nine original raw frames including CRCs. The file `release_20270101.tsv` preserves the hex exactly and uses millisecond offsets calculated from the local CET timestamps, relative to the first release Write in each snippet. The other reported test, third transmissions and full off-period histories were not supplied.

Whitespace-separated columns: `address first_tx first_rx_ms first_rx notification_ms notification second_tx_ms second_tx second_rx_ms second_rx first_echo_tenths second_echo_tenths`. The missing Notification is marked `-1 -` rather than reconstructed. Both first Responses carry the previously held value (26.6 and 28.6 °C), both second Responses contain the reported internal value (21.7 and 28.1 °C), and the first snippet includes an independent 21.7 °C Notification before the second Write.

Andreas used a separate YAML sender that issued three Writes about 5 s apart, regardless of a Response. The native regression validates both exchanges and the optional Notification with the production decoder and establishes a synthetic pre-release session with the same prior value. It replays the first actual Response (and the available Notification), checks that neither retry policy sends a duplicate, and verifies that the later unmatched Response cannot re-enable the sender or turn the status into verified restoration. This is not hardware validation of the experimental PR, missed-response retry, alternative readback policy or cooling.
