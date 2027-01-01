# Supervised NASA external-temperature capture (Lukas / wexmake)

Source: [PR #406, comment 8250616335](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/pull/406#issuecomment-8250616335), `samsung-nasa-2026-12-30_2241_pr406-6753db2.log.gz`.
Capture: 2026-12-30 22:41 to 2026-12-31 02:43 UTC, tested revision `6753db2`, indoor address `20.00.02`, source `50.00.00`, heating. Other indoor units used a separate YAML sender at the same source address.

This fixture preserves **unaltered raw NASA frames** (including CRC) for all 56 normal writes and six releases, their correlated Responses, and the first independently matching 0x4203 and 0x4204 Notifications before the next transaction or stop. Only the selected protocol frames and relative millisecond offsets are retained; Wi-Fi details, MAC/IP addresses, entity names, wall-clock timestamps and unrelated traffic are omitted.

Whitespace-separated rows:
- `W TX echo_ms RX 4203_ms 4203_notification 4204_ms 4204_notification encoded_value 0`. Missing notifications are represented by `-1 -`. 0x4203 must match exactly; 0x4204 is within the configured 0.5 K tolerance.
- `R TX echo_ms RX report_ms first_4203_notification stop_reason stop_frame echoed_value reported_value`. The manual stop has no frame (`-`); off and mode use their captured operating-state Notifications. First three releases had retry disabled; last three enabled.

Raw frame timestamps are relative to the individual TX. The native test establishes separate fresh heating sessions and aligns the packet sequence, checks the actual encoded TX bytes, validates received CRCs with the production decoder, and replays selected Notifications at captured offsets. Synthetic status refreshes isolate the protocol evidence from omitted background traffic. This is not a complete time-series replay or proof of the physical control loop.

Observed: 56/56 normal Responses, 54/56 exact independent 0x4203 readbacks, 51/56 strict 0x4204 matches (remaining transactions ended at a stop), six correlated release Responses and subsequent 0x4203 Notifications within 0.674–5.789 s. No missed release Response or actual retry occurred. The test does not establish model-independent recovery or cooling behavior.
