# External room temperature (NASA, experimental)

**Supervised experiments only. One community heating installation has passed a re-test of revision `032e0b0`, including physical release in three cases. The updated release/retry and alternative verification revision still needs device validation; production use remains blocked.**
This optional feature sends an external Celsius measurement to one NASA F1/F2 indoor
unit. It is disabled by default, including after every ESP restart. It does not
change the climate entity's setpoint, temperature offset, display-light switch, or
other indoor units. Non-NASA and EHS/F3/F4 zone control are outside its scope.

**Stopping writes is not a verified fallback to the indoor NTC.** Community reports
describe the last injected value remaining latched, including continued heating,
until the air conditioner is power-cycled. Turning this feature OFF, disconnecting
Home Assistant, rebooting ESPHome, or a sensor fault cannot by itself prove
that the unit has returned to its physical sensor. On 2026-12-28 a community
tester demonstrated `0x7FFF` release on one multi-split NASA installation in
heating and idle. On 2026-12-29 [Lukas tested the draft](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/pull/406#issuecomment-8200881447) on an AJ052TXJ3KG/EU system in heating: 32/32 writes received a correlated Response, 30/30 completed reported matches, and manual release returned to the internal reading. Off/fan release received a Response but physical restoration could not be distinguished. This is one installation; unattended/production use remains blocked.
On 2026-12-30 [Lukas re-tested `032e0b0`](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/pull/406#issuecomment-8222387485) on the same AJ052TXJ3KG/EU heating installation using a direct on-change Home Assistant sensor: 32/32 correlated Responses (29 normal writes and three releases), 28/28 completed exact `0x4204` matches, median 162 s to match. All three releases (manual disable, indoor power off and switching to fan mode) returned to the independently distinguishable internal-sensor reading and reported `response_received_unverified`. That status intentionally remains unverified for other models. No cooling or single-split validation follows from this test.

[Andreas supplied four HA history CSVs](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/pull/406#issuecomment-8235632748) for two indoor units. Over 257.25 combined valid device-hours in heating with power ON, 0x4203 was within 0.5 K of the sent temperature for at least 99.97% of recorded time in each file; 0x4204 never matched that tolerance. A fixed 3 K correction fit only 63.63% and 24.80% of recent thermostat-on intervals on the respective units. This makes a fixed correction unsuitable. A separate opt-in verifies the reported external reference instead, without claiming physical control or changing the value sent. The strict 0x4204 policy remains the default. These histories have no raw response correlation or independent control/physical release evidence.

[Lukas supervised a re-test of revision `6753db2`](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/pull/406#issuecomment-8248607804) on a second indoor address (20.00.02) of the same AJ052TXJ3KG/EU heating installation: 56/56 normal writes and 6/6 releases received correlated Responses, 51 completed strict reports matched, and all six releases returned to the independently distinguishable internal reading within 1–6 s. Three releases with optional retry enabled needed only one attempt; no timeout/recovery path was exercised. The new alternative 0x4203 policy was not enabled, and cooling was not tested. [The full raw log](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/pull/406#issuecomment-8250616335) confirms 54/56 exact independent 0x4203 readbacks and the 51 strict matches before stop, plus six release Responses followed by notifications consistent with the internal reading after 0.7–5.8 s. The selected original frames and relative timing are now native regression fixtures. The reported status-entity timing issue is addressed by retaining the last completed verification separately from the current phase; that newer status-only revision is not yet hardware-verified. These remain model-specific observations, not a physical-control or recovery guarantee.

[Andreas reported three further heating release trials on 2027-01-01](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/pull/406#issuecomment-8290936146) using his separate YAML `publish_data_once` sender, not this experimental component. Both indoor addresses (20.00.00 and 20.00.01) returned to the observed internal reading in 5–10 s; during pauses of 15, 30 and 60 min neither reverted to the held value, and new writes were accepted after 22–40 s. He sent three releases about five seconds apart. In the two published raw excerpts, the first correlated Response arrived in 33–75 ms and echoed 26.6/28.6 °C (previous values); the second Responses contained 21.7/28.1 °C. On 20.00.00 a separate 0x4203 Notification already reported 21.7 °C at 4.838 s, before the second Write. The other excerpt contains no independent Notification. Only nine raw frames were provided, not the full log or the third Writes. The draft native regression suite replays those frames, preserving CRCs and timing, and checks that the first Response ends the attempt without a duplicate, even with retry enabled. This corroborates the model-specific protocol observation, not the PR firmware, alternate 0x4203 verification, missed-response retry or cooling. The release status remains unverified.

Do not configure automations to enable this switch or re-enable it after faults.

See [Internal sensor restoration investigation](External-Temperature-Recovery.md)
for the evidence matrix, threat model, research exclusions and physical recovery
prerequisites. No model-independent release method has been verified.

## Evidence and protocol boundaries

The primary investigation is [issue #338](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/issues/338),
with context in [issue #130](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/issues/130)
and [discussion #261](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/discussions/261).

| Item | Interpretation and confidence |
| --- | --- |
| `0x4203` | Candidate external temperature, Variable, signed tenths °C. A community F1/F2 experiment reports successful `Write` (`DataType=2`) from `50.00.00` on AJ080TXJ4KG / R09TXEAAWKNEU. This is model-specific evidence, not a universal Samsung contract. |
| Source class `0x50` | WiredRemote. Configured explicitly per feature packet; normal JIG source `80.ff.00` and ordinary climate requests are preserved. An unused address must be established by bus inspection; no automatic controller impersonation. The experimental sender requires the normal `device_address` to remain at its default `80.ff.00` until combinations with alternative controller identities are independently tested. |
| `0x4204` | Unit-reported room/control temperature. Observed only. A post-send matching value is evidence of reported value adoption, not proof of physical regulation. |
| `0x4201` | Setpoint. Never used as the external temperature destination or fallback. |
| `0x4076`, `0x423A`, `0x42DA`, `0x4118` | Historical zone/source-selection experiments, especially EHS/F3/F4. No speculative write, read-to-write assumption, EEPROM change, or installer/service option is implemented. |

Community traces show cooling following the value while heating sometimes echoes
`0x4203` but retains the internal `0x4204`. Other models reportedly need installer
configuration; there is no validated universal setting. This feature deliberately
does not program those options. A successful protocol transaction does not establish
that either heating or cooling regulates safely on a particular unit.

The existing NASA encoder, CRC-checked decoder, UART silence arbitration, and send
queue are reused. There is no separate byte-scanning decoder. Every injection is a
single `Write`, with no retry or fixed duplicate send. Requests to other registers
retain their existing behavior.

## Configuration

Do not add this block to a live installation until bus conflicts and a supervised
recovery/power-isolation procedure have been reviewed. The acknowledgements are
required configuration gates, not evidence that an installation is safe.

This pilot configures **Office `20.00.01` only**. Living `20.00.02` and Kitchen
`20.00.00` must keep their existing definitions without an external-temperature
block. Do not change existing entity IDs when adapting it.

Example using a real Home Assistant temperature source, added to an otherwise
working ESPHome configuration with `api:` and the existing UART/bus definition:

```yaml
sensor:
  - platform: homeassistant
    id: office_external_temperature
    entity_id: sensor.office_temperature
    internal: true

samsung_ac:
  devices:
    - address: "20.00.01"
      # Keep the existing climate and other entity definitions here.
      external_room_temperature:
        experimental: true
        acknowledge_latched_temperature: true
        controller_absent_confirmed: true
        sensor: office_external_temperature
        source_address: "50.00.00"  # Example ONLY: verify it is unused on this bus.
        update_interval: 45s
        max_age: 120s
        observe_for: 60s
        response_timeout: 5s
        verification_timeout: 300s
        minimum: 5
        maximum: 40
        max_step: 5
        tolerance: 0.5
        experimental_verify_reported_4203: false
        acknowledge_unverified_control: false
        experimental_release_on_stop: false
        experimental_release_retry: false
        debug: true
        debug_raw: false
        enable_switch:
          name: "Office Experimental External Temperature Sender"
          id: office_external_temperature_sender
        input_temperature:
          name: "Office External Temperature Input"
        sent_temperature:
          name: "Office External Temperature Last Sent"
        reported_temperature:
          name: "Office External Temperature Unit Report"
        fresh:
          name: "Office External Temperature Fresh"
        reported_match:
          name: "Office External Temperature Reported Match"
        external_reported_temperature:
          name: "Office External Temperature Unit 4203"
        external_reported_match:
          name: "Office External Temperature Unit 4203 Match"
        thermo_demand:
          name: "Office External Temperature Thermostat Demand"
        status:
          name: "Office External Temperature Status"
        failures:
          name: "Office External Temperature Failures"
```

For a native ESPHome sensor, replace the `sensor:` section above with a real sensor
that publishes Celsius. For example, an externally wired SHT3x at I²C address `0x44`:

```yaml
i2c:
  sda: GPIO26  # Example pins: use the pins appropriate for your hardware.
  scl: GPIO32

sensor:
  - platform: sht3xd
    address: 0x44
    update_interval: 30s
    temperature:
      id: office_external_temperature
      internal: true
```

Use the source's **raw value in Celsius**: source filters, calibration filters,
heartbeats and throttle outputs are not used. Calibrate at the measurement source
before publishing its raw state. Direct use of a bus room-temperature entity or
this feature's own diagnostic output is rejected to prevent feedback. Indirect
feedback through HA/templates cannot be detected and must be excluded manually.

Freshness starts on an actual `add_on_raw_state_callback` event, never on polling a
cached `.state`, filter heartbeat, or enabling the feature. A **new raw event after
manual enable** is required before the first write. The HA integration can deliver
a cached snapshot on reconnect, and neither ESPHome nor this protocol proves the
age of the physical measurement behind that snapshot. Do not use an HA helper or
template that periodically republishes cached temperatures as a freshness source.
With a direct Home Assistant source that only publishes on change, the first write may wait until the next genuine change after manual enable (15 minutes in one re-test; subsequent re-arms took about two minutes). This is intentional; there is no cached-value shortcut. The indoor unit remains on its prior sensor reference during the wait; verify its actual state independently before enabling. Source update gaps of up to 89 minutes were reported on that installation. A longer `max_age` does not bypass the requirement for a fresh event after enable and increases stale-value exposure.

If the real sensor does not publish unchanged readings, this feature will expire
them; arrange genuine periodic measurement reports or keep it disabled. For a supervised event-driven source you may explicitly increase `max_age` (up to 2 h), but that prolongs the interval during which a failed source can leave a stale temperature active. Prefer the shortest interval supported by genuine source reports and never republish a cached value to fake freshness. A longer source age does not relax the independent indoor power/mode deadline.

| Option | Default / allowed range |
| --- | --- |
| `sensor`, `source_address`, `enable_switch` | Required. Source `50.cc.aa`, target `20.cc.aa`; `ff` channel/device addresses forbidden. |
| Three acknowledgement flags | Required `true`. |
| `update_interval` | 45 s; 30–300 s. |
| `max_age` | 120 s; at least update interval, at most 7200 s. Applies only to raw input; indoor power/mode have an independent 300 s deadline. |
| `observe_for` | 60 s; 30–300 s after bus processing starts. Passive controller detection. |
| `response_timeout` | 5 s; 1–10 s from actual UART send. |
| `verification_timeout` | 300 s; 45–300 s from actual UART send for reported temperature to follow. |
| `minimum`, `maximum` | 5–40 °C software envelope; configurable within −20–60 °C, minimum below maximum. This is not a hardware rating. |
| `max_step` | 5 °C between accepted raw events; 0.1–20 °C. |
| `tolerance` | 0.5 °C for reported match; 0.1–2 °C. |
| `experimental_verify_reported_4203` | False; separate supervised alternative, requires `acknowledge_unverified_control: true`. |
| `acknowledge_unverified_control` | False; required acknowledgement for the alternative, not a safety guarantee. |
| `debug`, `debug_raw` | Both false by default. Raw logging additionally requires VERY_VERBOSE logger level. |
| Diagnostic entities | All optional. `enable_switch` always starts OFF; restore modes and inversion are rejected. |

## Runtime and diagnostics

1. Remain disabled at boot; observe the bus for the configured duration. Seeing
   **any** WiredRemote `0x50` or WiFiKit `0x62` source blocks the feature until an
   ESP restart and manual conflict review, even if it addresses another unit.
   This conservative detector is best effort: a silent controller can appear later,
   lost packets can hide one, and passive absence cannot prove address ownership.
   Exact recent loopback of one of this bridge's writes is excluded across configured
   units. Two independent bridges with identical addressing cannot be distinguished.
2. Require a fresh, finite, plausible measurement and recent indoor power ON plus
   Cool or Heat notifications. Auto, Dry, Fan, unknown/stale operating state, or a
   controller conflict prevents enable. Enabling does not change the AC mode/power.
3. After manual enable, wait for a new raw measurement. Queue one Write. Recheck
   freshness, power, mode, conflicts, session and latest rounded sample immediately
   before UART transmission. Canceled/superseded work cannot send later. Queue
   admission is limited to 16 total pending entries; injection waiting 5 s faults.
4. Require `Response` containing `0x4203` and the exact encoded value from the target
   indoor source, addressed to the configured source, with the sent packet number.
   ACK never confirms acceptance. NACK, unsupported `0xFFFF`, mismatch, or missing/
   late response faults without retry. Packet number correlation is bounded in time;
   NASA's 8-bit sequence is not an authenticated transaction identifier.
5. Separately require a new, post-send unit `Notification` for `0x4204` within the
   tolerance and deadline. `reported_match` compares that report to the last sent
   value; the `reported_match` phase additionally requires the correlated echo.
   Neither proves physical control or source selection. Heating/cooling must be
   assessed separately. A later divergent report faults. Some units report `0x4204` about every 162 s, so the default deadline is 300 s. A unit whose `0x4204` does not follow the injected value is not supported by this conservative verification; do not apply a fixed heating offset or fall back automatically. The separate supervised alternative below is not proof of control. The reported 2 K and 5 K heating compensation differences may depend on installer settings; those are not changed by this feature.
6. Refresh no faster than the configured interval after actual send and only after
   all evidence required by the selected verification policy. Sensor expiry, invalid/implausible input, bus failure,
   unit power OFF, mode change, invalid operating report or verification failure
   disables the sender and requires manual rearm after investigation.

`sent_temperature` is the last actual UART transmission, not a queued value.
`reported_temperature` is the last valid observed `0x4204`, which may become stale;
it is not substituted into climate state. `fresh` refers only to the raw input.
`reported_match` is cleared on a new transmission, fault or manual disable.
`status` includes the current phase and reason, plus `last_verification=none`,
`last_verification=reported_match` (strict), or `last_verification=external_reported_match`
(alternative). The latest completed verification stays visible while another write is
queued or in flight; it is historical evidence for the current enabled session,
not confirmation that the new write or physical control succeeded. The current
match binary sensors still clear on actual transmission, and the retained result
clears on fault, disable or re-arm. `failures` counts session faults and resets
on ESP restart. Diagnostics are published on change to avoid routine log floods.
The enable switch being OFF means this sender has stopped, **not** that the unit
uses its internal sensor. Other temperature/UI values can remain stale.

No guessed fallback temperature, setpoint copy, automatic power-off/on, service-mode
write, auto rearm, or automatic display suppression is implemented. Normal climate
commands remain available to the operator; their power/mode reports invalidate an
active injection session. Sensor-step validation retains its last accepted baseline
across sessions; investigate a large discontinuity instead of repeatedly rearming.

## Experimental alternative verification (default OFF)

For units that reproduce the 0x4203/0x4204 difference, the optional per-unit
policy requires both of these extra flags in the existing `external_room_temperature`
block. Do not enable this on a production or unattended installation.

```yaml
experimental_verify_reported_4203: true
acknowledge_unverified_control: true
```

- The exact, timely, correlated `Response 0x4203` remains mandatory for every write.
- A separate **target indoor Notification of 0x4203 after that Response**, within
  the configured tolerance and verification deadline, and a valid target 0x4204
  Notification after actual transmission are both required. Neither a cached
  value, the Response itself, a Notification before the Response nor another
  unit's report is sufficient.
- In this policy, 0x4204 is monitored but need not numerically match the sent
  value. `reported_match` retains its original meaning; it may legitimately be
  false while `external_reported_match` is true.
- The phase `external_reported_match` and reason
  `echo_and_external_report_match_control_unverified` describe protocol evidence
  only. They do not certify the indoor unit uses the external reference for regulation.
- Missing, late, invalid or subsequently divergent required reports, all other
  safety guards and release handling remain fail-closed. There is no automatic
  fallback between policies, no automatic compensation and no new wire command.
- `external_reported_temperature` displays the last observed 0x4203;
  `external_reported_match` compares a post-echo observation to the actual
  last sent value and clears on new send, fault or disable.
  `thermo_demand` records 0x4028 (0 off, 1 on, unknown otherwise);
  it is diagnostic only and is not a compressor signal or control gate.
  Last observations may be stale.

The CSV histories do not contain Responses or packet timestamps; they cannot
verify the stricter transaction requirement. Confirm that behavior on real hardware
with raw NASA captures under independent physical supervision and an established
recovery procedure. Verify actual room regulation separately before considering
any model supported. The default policy and all acknowledgement gates are unchanged.

## Experimental release (default OFF)

`experimental_release_on_stop: true` is a separate per-unit opt-in for supervised
validation only. Keep it absent/false for ordinary passive or existing draft tests.
After an actual external temperature write in this ESP boot, a manual disable or
session fault requests a NASA `Write 0x4203 = 0x7FFF` from the same configured
source to the individual indoor address. It cancels any pending normal write
first. If the bus is unavailable, a conflicting controller is observed, the queue
rejects the operation or its five-second deadline expires, the attempt stops.
It cannot issue a release after power loss or reboot and cannot guarantee that
a delivered frame is obeyed. No installer settings, `0x8000`, or `0xFFFF` are sent.

`experimental_release_retry: true` is a **second, independent opt-in (default
false)** requiring `experimental_release_on_stop: true`. It permits at most one
additional release frame after the first was actually transmitted and its
`response_timeout` expired without a correlated Response, ACK or NACK. It uses a
new packet number and the same silence-gated guard, with a five-second queue
window measured from the original response deadline. A late correlated reply to
the first attempt cancels a queued retry before it is transmitted; after the
second transmission only its packet number can complete the transaction.
Controller conflict, observed bus loss, queue rejection or expiry aborts the
attempt without further retries. No boot-time release, repeated disable-triggered
retry or automatic rearm occurs. Ordinary measurement writes never retry.
The default remains a single release attempt. Do not enable the retry without
a supervised, independent recovery procedure.

The status diagnostic appends `release=pending`, `release=retry_pending`,
`release=sent_unverified`, `release=response_received_unverified`,
`release=no_response_unverified`, `release=nack_unverified`, or a blocked/timeout/rejected
unverified result. A Response must match the target, destination, packet number
and Variable `0x4203`; the payload can contain the previous temperature.
`release_correlated=1` in DEBUG identifies a matching release Response/ACK/NACK
separately from normal measurement `correlated`. WARN release logs show the
number of actual attempts (`attempts=1` or `attempts=2`). A correlated ACK
suppresses a retry but does not satisfy the response deadline; it remains
`no_response_unverified` if no matching Response follows.

[Lukas supplied the raw captures](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/pull/406#issuecomment-8234399993):
all three release Responses echoed the previous external value (22.5, 22.4,
22.2 °C) rather than `0x7FFF`; subsequent notifications showed 26.6, 26.6,
26.3 °C respectively, consistent with the observed internal sensor on his system.
In his separate queued YAML sender, 2 of 386 normal writes had no Response; both
were followed by an outdoor notification despite more than one second of prior
bus silence. The logs do not prove which transmission was lost or corrupted.
The new retry has offline coverage, not live hardware validation. A missing
Response or a sent/received release remains unverified; do not delay independent
recovery while waiting for it.

Even a received ACK or normal temperature report does not prove the selected
sensor. Verify independent room measurements and actual control response in
each operating mode before considering the model supported. Cached HA values
remain a freshness limitation; the sender cannot distinguish a repeated cached
float from a new measurement. The existing source expiry applies if updates stop.

## Logs and supervised pilot procedure

For transaction logs add to the existing logger configuration:

```yaml
logger:
  level: DEBUG
  logs:
    samsung_ac.external_temp: DEBUG
```

INFO/WARN record starts, enable/disable, faults, controller detection and the
unverified fallback condition. With `debug: true`, DEBUG includes input validation,
freshness transitions, scheduling, source/destination, type, packet number, encoded
value, echo correlation, reported difference, mode and power. For an explicitly
requested raw capture use `debug_raw: true`, `logger.level: VERY_VERBOSE`, and the
tag level `VERY_VERBOSE`. RX raw lines are decoded/validated frame re-encodings;
the existing raw UART logger is the source for discarded/CRC-failing bytes.
There is no credential/entity-name logging in this feature.

Illustrative sequence, **not a hardware capture**:

```text
state=awaiting_new_sample reason=manual_enable_requires_new_sample
event=sent source=50.00.00 class=50 type=Write msg=4203 encoded=213 value=21.3 pn=7 retry=0
state=awaiting_report reason=echo_received_control_unverified
requested=21.3 reported=21.3 difference=0.0 echo_correlated=1 mode=1 power=1 control_loop=unverified
state=reported_match reason=echo_and_report_match_not_control_proof
event=fault reason=sensor_stale last_sent=21.3 fallback=unverified latched_possible=1 manual_rearm=required
```

Before any single-unit pilot, capture the idle F1/F2 bus, identify every controller and
verify addressing/electrical compatibility. Establish a supervised manufacturer-
appropriate power-isolation/recovery procedure first. Keep all other indoor
units outside the feature. Observe baseline power/mode, internal report, external source,
setpoint, room conditions and actuator/compressor behavior. Enable only the selected
unit on the isolated pilot bus and retain raw traces with timestamps. Independently test Cool and Heat and
compare the actual regulation response with a separate physical thermometer.

Exercise disconnect, NaN/out-of-range source, stale source, power/mode changes,
missing echo/report, restart and manual disable while attended. Expect the sender
to stop; if the pilot option is enabled and bus conditions allow, a release is attempted (at most two actual transmissions only with the separate retry opt-in). Separately determine whether the **unit** still holds the injected value.
Do not infer safe fallback from an OFF switch, ACK, matching report, or lack of new
writes. No physical test, deployed firmware, flash or recovery procedure has been
performed or certified by the offline regression tests.

## Developer verification

Run `test/test_external_temperature.cmd` on Windows with g++ available, or
`sh test/test_external_temperature.sh` on Linux. The native suite covers disabled
startup/rearm, signed encoding/CRC, Cool/Heat evidence fixtures, exact correlation,
ACK/NACK, invalid/stale inputs, rollover, queue guards/timeouts, conflicts, operating
state changes, multi-unit isolation, the three CRC-validated release captures, outdoor notification replay, bounded opt-in retry, late-reply cancellation and release debug correlation. Run the real ESPHome schema test
`python test/test_external_temperature_schema.py` alongside the existing NASA,
display, Non-NASA queue and climate custom-mode regressions. The existing Arduino
and ESP-IDF CI configs include an unavailable test source and all diagnostics to
compile the optional feature while the sender remains OFF. These are software
fixtures, not hardware validation.

The original four Andreas CSVs are kept in `test/fixtures/external_temperature/andreas/`. Run `python test/test_external_temperature_csv.py` for the interval-weighted data regressions. Selected observations also exercise the default and alternative policies via synthetic CRC-valid packets in the native suite. These are not raw-frame replays of Andreas’s HA histories. The separate January release excerpts are stored as `test/fixtures/external_temperature/andreas/release_20270101.tsv` and are replayed with the production packet decoder in the native suite.
