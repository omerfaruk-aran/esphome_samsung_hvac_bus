# Internal sensor restoration after external temperature injection

Investigation dates: 2026-11-04 through 2026-12-31. Scope: PR #406, NASA F1/F2 sender.
**One community installation has re-tested revision `032e0b0` successfully in heating, including three independently distinguishable physical releases. The updated release/retry and alternative verification revision has not been tested on live hardware.**

## Decision — updated 2026-12-31

The November finding below remains historical: no manufacturer-documented,
model-independent release was identified then. New community evidence changes the
model-specific picture. [Lukas (wexmake), #338](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/issues/338#issuecomment-8147810973)
reports that a single F1/F2 `Write 0x4203 = 0x7FFF` from class `0x50` released the
latched temperature on an AJ052TXJ3KG/EU multi-split with two AR60F09 and one
AR60F12 indoor units. The internal sensor tracked changing conditions again
while heating and after bus/IR off/on. A fresh normal external write was also
accepted again. These are reported observations, not a manufacturer guarantee.

Earlier [tests from the same reporter](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/issues/338#issuecomment-8146271455)
showed that `0x8000` and `0xFFFF` instead became invalid physical-temperature
references. Never send them as release markers. Heating tests and idle tests on
one multi-split system cannot establish cooling, single-split, EHS or other
firmware behavior. Cooling and watchdog observations with the separate YAML sender have since been supplied in #338. They do not establish physical recovery on other models.

The draft now supports a **default-OFF, explicit supervised-pilot-only**
`experimental_release_on_stop` option. After an actual measurement write in
the current ESP boot, disabling or faulting the sender may queue one
`0x7FFF` release using the existing guarded NASA single-shot transport. A
controller conflict, unavailable bus, expiry or queue rejection blocks the
attempt. An unsent measurement never triggers release. There is no boot-time
release, automatic rearm or power-cycle behavior. The status
`sent_unverified` means only that the release frame was transmitted, not
that the physical NTC was restored. A correlated `Response` containing `0x4203` within the configured timeout changes the status to `response_received_unverified` even if it echoes the previous external value, as observed by Lukas. Missing or negative responses give `no_response_unverified` or `nack_unverified`.
The new separate `experimental_release_retry` switch in YAML defaults to false
and requires release opt-in. It allows one additional guarded release only after
the first actual transmission times out without a matched Response/ACK/NACK.
The retry queue expires five seconds after the first response deadline; a late
matched reply cancels the queued retry, and an observed bus loss or controller
conflict blocks it. No response, ACK or retry proves physical restoration.
See [release configuration and logging](External-Room-Temperature.md#experimental-release-default-off).

Keep PR #406 in draft. Unattended/production operation remains blocked; a
crashed/unpowered ESP cannot send a release. Before any hardware test, establish
an independent manufacturer-appropriate stop/recovery procedure. [The preceding draft revision was tested by Lukas](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/pull/406#issuecomment-8200881447): 32/32 correlated writes in heating, manual release returned to the internal reading, and off/fan responses were received without conclusive physical restoration. [The next revision was re-tested](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/pull/406#issuecomment-8222387485) in heating on the same installation: 29 normal writes and 3 releases received correlated Responses (32/32), 28 completed normal reports matched, and all three releases (manual disable, power off, fan mode) restored the separately visible internal reading. These are reported results on one system, not a universal guarantee; cooling, other firmware and the synchronized draft remain unverified. Two of 386 writes on a separate queued sender had no Response due to possible bus collisions. [Raw logs](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/pull/406#issuecomment-8234399993) show three matching Responses with the previous external temperatures and subsequent notifications consistent with the internal sensor, plus two unrelated outdoor-unit broadcasts following missed normal-write Responses on the separate YAML sender. No release loss was recorded there and the collision cause is not proven. The new draft replays these captures offline; the original single-shot release remains the default and the retry is untested on hardware. Independent recovery must still be available. [Another tester reports a roughly 3 K difference](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/pull/406#issuecomment-8222905249) between 0x4203 and 0x4204, with changes during thermostat transitions; a verified per-device offset cannot be inferred. [Four subsequent CSV histories](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/pull/406#issuecomment-8235632748) show strong 0x4203 readback agreement but no strict 0x4204 match in the valid heating intervals. The new independently acknowledged, default-off alternative requires the correlated Response, a subsequent 0x4203 Notification and a valid post-send 0x4204 Notification. It tracks thermostat demand separately and never claims physical regulation or restoration. See [alternative verification](External-Room-Temperature.md#experimental-alternative-verification-default-off). The off-period observations do not contain a captured 0x7FFF release transaction and cannot establish restoration.

On 2026-12-31 [Lukas re-tested `6753db2`](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/pull/406#issuecomment-8248607804) on a second indoor unit of the same heating installation: 56/56 writes and 6/6 releases had correlated Responses; each release returned to the observed internal reading within 1–6 s. With retry enabled, all three releases completed on the first attempt; no missed release Response occurred, so retry recovery itself remains hardware-unverified. The alternative verification policy and cooling were not tested. [The complete compressed log](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/pull/406#issuecomment-8250616335) was subsequently provided. Offline analysis of the approximately four-hour, 110,685-line capture confirmed 56/56 correlated normal Responses, 54/56 exact independent 0x4203 readbacks and 51/56 strict 0x4204 matches before the next transaction or stop. Two writes ended before independent 0x4203 readback; the other three incomplete strict checks had 0x4203 readback but no matching 0x4204 before stopping. All six release Responses echoed the previous value and were followed by a 0x4203 Notification consistent with the observed internal reading after approximately 0.7–5.8 s. Selected unmodified CRC-bearing frames, timing offsets and stop notifications are replayed in the native regression suite, not the complete installation history. No actual release retry occurred. These facts do not prove physical control or generic recovery. The later status-only revision has not been tested on hardware.

[Andreas reported three further heating release trials on 2027-01-01](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/pull/406#issuecomment-8290936146) using his separate YAML `publish_data_once` sender, not this experimental component. Both indoor addresses (20.00.00 and 20.00.01) returned to the observed internal reading in 5–10 s; during pauses of 15, 30 and 60 min neither reverted to the held value, and new writes were accepted after 22–40 s. He sent three releases about five seconds apart. In the two published raw excerpts, the first correlated Response arrived in 33–75 ms and echoed 26.6/28.6 °C (previous values); the second Responses contained 21.7/28.1 °C. On 20.00.00 a separate 0x4203 Notification already reported 21.7 °C at 4.838 s, before the second Write. The other excerpt contains no independent Notification. Only nine raw frames were provided, not the full log or the third Writes. The draft native regression suite replays those frames, preserving CRCs and timing, and checks that the first Response ends the attempt without a duplicate, even with retry enabled. This corroborates the model-specific protocol observation, not the PR firmware, alternate 0x4203 verification, missed-response retry or cooling. The release status remains unverified.

## Three different outcomes

| Outcome | Evidence required | Current implementation |
| --- | --- | --- |
| Stop transmission | No new writes; queued generations canceled | `enable(false)`, faults, and send-time guards stop this sender. This does not clear a value already held by the indoor unit. |
| Change selected sensor | Model-specific selection semantics and readback | Optional release attempt (one additional attempt only with separate opt-in); echoing a value or displaying it does not identify the physical sensor selected in every control path. |
| Restore physical NTC control | Independently measured room conditions and regulation response in each mode, with known configuration and no injector | Unverified. An OFF switch, reboot, ACK, `Response 0x4203`, or matching `Notification 0x4204` cannot certify this. |

## Evidence matrix

Confidence describes the evidence within its stated scope, not universal applicability.
Manufacturer documentation is high confidence for that product's documented interface;
community observations are medium confidence for the reported setup; extrapolations
and unnamed-model claims are low confidence. No row verifies fallback on the intended pilot unit.

| Source | Scope and observation | Confidence / limitation |
| --- | --- | --- |
| [wexmake, #338](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/issues/338#issuecomment-8147810973) | AJ052TXJ3KG/EU, three wall units: release with `0x7FFF` during heating and idle; internal readings continue after bus/IR off/on. | Medium for that system; firmware, cooling, other models, watchdog and raw response evidence remain open. |
| [dettofatto, #338](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/issues/338#issuecomment-4883277024) | AJ080TXJ4KG with R09TXEAAWKNEU: F1/F2 `Write 0x4203`, source class `0x50`; `0x4204` reportedly follows after about 30 seconds. | Medium, model-specific injection evidence. The author later clarifies this was cooling testing; no restoration procedure demonstrated. |
| [Latching and decoder correction](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/issues/338#issuecomment-5624904752) | Reporter says the last value persists when transmissions stop. Earlier YAML scanned arbitrary byte pairs and could fabricate plausible temperatures. | Medium hazard evidence; indefinite persistence is a reporter claim, not a manufacturer guarantee across models. Only CRC-validated, message-aligned traces are usable. |
| [Cool/Heat setup](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/issues/338#issuecomment-5632219119), [behavioral follow-up](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/issues/338#issuecomment-5633289467) | AJ040TXJ2KG/EU with AJ026TN1DKG/EU: heating echoes injected values but reportedly regulates using internal temperature; cooling follows external values. | Medium; separate mode behavior and fan-response observations, not controlled manufacturer validation. Echo is insufficient. |
| [WiFi kit conflict / scope correction](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/issues/338#issuecomment-5632518200) | MIM-H04EN `62.00.64` identified as a possible competing controller; original author had not tested heating. | Medium for observed topology; register contention in that installation remains a hypothesis. |
| [Service-setting report](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/issues/338#issuecomment-6401589952), [follow-up](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/issues/338#issuecomment-6473225265) | Posters report heating adoption after an IR service/EEPROM option change; follow-up warns about latching until power cycle. | Low for transfer to other units: complete model/firmware/option applicability is not established. No procedure or option values are prescribed here. Persistent option programming violates this investigation's scope. |
| [Continued heating report](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/issues/338#issuecomment-6473329744) | Unit reportedly stuck at 21 degrees with continued full heating until reset. | Medium hazard report, low confidence about exact reset semantics/model because these are unspecified. It does not establish an emergency recovery method for another system. |
| [F3/F4 Modbus experiment](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/issues/338#issuecomment-3961943767) | Gateway-based external sensing after controller configuration. | Medium for that gateway installation. It is not direct F1/F2 `0x4203` release evidence. |
| [70p4z EHS zone experiment, #130](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/issues/130#issuecomment-3047925736) | F3/F4 zone Notifications: `0x423A` with `0x4076`, and `0x42DA` with `0x4118`; `0x4203` described as effectively read-only on MIM E03CN. | Medium for the reported zone path, low for extrapolation to split F1/F2. No release/persistence proof. Sensor disconnection experiments in that thread are not recommended. |
| [Intesis INMBSSAM001R100 manual, r1.4, section 4.2.3, p.12](https://www.hms-networks.com/docs/default-source/products/intesis/manuals-and-guides---manuals/user-manual-inmbssam001r100.pdf) | Modbus register 22 (protocol) / 23 (PLC) starts at `-32768` (`0x8000`), meaning no external reference through that gateway. The selected alternative can be return-air or a configured remote sensor. | High for gateway semantics. The manual supplies no corresponding NASA reset frame. **Do not put `0x8000` into NASA `0x4203` as a reset.** |
| [Samsung MWR-WE10 installation manual, DB98-32811A-08, printed p.20](https://s3.amazonaws.com/samsung-files/Tech_Files/Controls/Local%20Control/Installation%20Manuals/MWR-WE10/MWR-WE10_IM_32811A-08_ENGLISH_140613.pdf) | Documents indoor versus wired-controller sensor selection and averaging options in that controller's service settings. | High for MWR-WE10 options, not applicability to an unspecified indoor unit. It does not document a generic volatile NASA release after injection. |

## Research candidates: not transmission instructions

| ID | Reported context | Missing proof |
| --- | --- | --- |
| `0x4076` | EHS zone-1 sensor enable/selection candidate | No evidence that clearing it releases F1/F2 `0x4203`, is volatile, or is valid on the pilot model. |
| `0x423A` | EHS zone-1 temperature candidate | A temperature field is not a release operation; no reset sentinel established. |
| `0x4118` | EHS zone-2 sensor enable/selection candidate | No cross-model mapping, persistence contract, or NTC recovery evidence. |
| `0x42DA` | EHS zone-2 temperature candidate | No reset semantics established. |

F1/F2 and F3/F4 are distinct interfaces; EHS hydraulic zones and split-unit room
control must not be treated as interchangeable because they share message IDs.
Packet type, addresses, controller firmware, bus electrical interface and service
configuration are part of the evidence. Never derive a reset by inverting a reported
enable bit. `0x4201` is the setpoint, not an internal NTC value to copy as fallback.
Zero, `0xFFFF`, `0x8000`, and the last measured room value are not proven release
tokens. The December pilot implementation only supports the reported `0x7FFF` marker, with explicit opt-in; no other candidate or service setting is written.

Service-setting prerequisites must be verified against the exact indoor/outdoor
and remote models and manual revisions by Samsung service personnel. Record the
existing configuration and heating compensation/averaging behavior. Do not change
EEPROM, installer options or sensor wiring to make this experiment pass. If the
existing configuration cannot support the test without those changes, stop here.

## Fail-safe threat model

| Failure | Existing software response | Residual physical risk / prerequisite |
| --- | --- | --- |
| HA state stops arriving | Input expires after `max_age`; sender faults and requires rearm | Last injected value can remain latched. HA availability alone is not a safety interlock. |
| HA republishes stale cache or reconnect snapshot | Raw-event timestamp can become fresh; a new event after enable is required but does not prove physical measurement age | Unresolved. Validate acquisition timestamps/sequence and upstream sensor health externally; do not use periodic cached helpers as freshness evidence. |
| Lost Zigbee reports / dead battery | No raw events eventually causes expiry; unchanged genuine reports remain valid | Cached Zigbee/HA republishing can mask loss. Monitor actual acquisition and battery/link independently; software cannot infer this from a float. |
| ESP reboot | New instance starts OFF; prior session is not restored | Indoor state is not reset by ESP reboot. Do not rearm to conceal the hazard. |
| ESP crash, power loss or failed transceiver | Software watchdog/fault handling may not execute; no reliable final packet | Unit may keep operating with a frozen temperature. Recovery cannot depend on the failed ESP, HA, or the same bus. |
| AC or whole-system power loss / partial restoration | Sender remains OFF after an ESP restart; a running ESP detects only the status it receives | Do not assume all indoor/outdoor/controllers lost power together, that the latch cleared, or that auto-restart is safe. Isolate and verify using the exact manufacturer procedure. |
| Bus busy, lost packets, conflict or duplicate address | Guarded send expiry; no measurement retries; one optional release retry after no reply; echo/report timeout; observed `0x50`/`0x62` conflicts block until restart/review | Silent controllers/identical frames may evade detection. Another controller can continue writing. Passive absence is not ownership proof. |
| Value latches; heating or cooling diverges | Fault disables this sender; OFF and invalidated evidence are diagnostic only | Could sustain heating/cooling. Independent thermometer, continuously attending operator and manufacturer-approved physical stop are required. |

Stopping an active injector removes future updates, including potentially useful
ones; it does not repair the unit's control reference. An HA automation or an ESP
power-OFF command shares failure paths and is not a substitute for an independent
physical recovery plan. No automatic OFF or power-cycle behavior is added.

## Prerequisites for a future supervised test

This document does not authorize deployment or injection. Begin with passive-only
capture without an `external_room_temperature` block or custom UART transmit
automations. Normal bridge controls are not a receive-only electrical interface;
avoid control actions and use a qualified receive-only capture arrangement if
absolute bus silence is required.

Before any separately authorized active test:

1. Record complete indoor/outdoor/controller model and firmware identities, bus
   topology, source addresses and existing options. Obtain the matching Samsung
   installation/service instructions and have a qualified person establish a
   recovery plan that needs no EEPROM/installer changes. Missing procedure is a blocker.
2. Identify **all** relevant power supplies and the actual isolation/stop facilities,
   including shared outdoor equipment and other rooms. Determine effects on occupants,
   auto-restart, compressor restart delays and any required discharge/wait periods
   from those model-specific instructions. No universal isolation duration is asserted.
3. Keep the injector OFF throughout planning. Establish normal NTC regulation using
   an independent calibrated thermometer and observed unit behavior. Baseline `0x4204`,
   setpoint, mode and power are supporting data, not sole proof.
4. Limit any future pilot to Office `20.00.01`; protect Living `20.00.02` and Kitchen
   `20.00.00` from shared-system effects. Set physical temperature/time abort limits
   appropriate to the installation before testing; continuously attend the equipment.
5. Capture CRC-validated addressed frames, actual measurements, controller state and
   actuator behavior with timestamps. Evaluate heating and cooling separately.

## Physical recovery decision procedure (not executed)

On unsafe regulation, stop the experiment and use the pre-established independent,
manufacturer-approved stop/isolation method. An ESP switch or IR OFF is not assumed
to clear the latch. A qualified person must apply the exact equipment isolation
procedure to all required supplies; do not hot-unplug controllers/sensors, open
energized equipment, or improvise repeated breaker cycling. Follow the applicable
wait/discharge and restart requirements rather than a generic timer.

Prevent all injector automations/bridges from resending on restoration. Re-energize
only as the manufacturer permits and under supervision. Establish normal control
against the independent thermometer with injection absent, separately in the modes
to be used; check options, alarms and any auto-restart. A cleared display or matching
`0x4204` is not sufficient. If physical regulation cannot be established, leave the
equipment safely stopped/isolated according to that procedure and escalate to
Samsung service. Community power-cycle reports justify investigating this path,
but do not certify it or prove that persistent sensor-selection options were cleared.

## Offline regression boundary

The descriptions and results dated 2026-11-04 in this section are historical. The December opt-in release path is additionally covered by native tests for exact wire encoding, manual disable and stale/invalid input, unverified status, cancellation, rejection, timeout, conflicting controllers, no startup release, raw capture replay, bounded retry, late replies and debug correlation.

### Existing implementation reviewed

`components/samsung_ac/protocol_nasa.h` maps `0x4201` to setpoint, `0x4203`
to the experimental external input and `0x4204` to the reported room value.
`NasaProtocol::process_external_packet()` delivers validated decoded packets to
registered observers. `Samsung_AC_External_Temperature::setup()` attaches only a
raw sensor event callback; it does not restore an enabled session or seed freshness
from cached sensor state.

In `external_room_temperature.cpp`, `begin()` leaves the sender Disabled.
`enable(true)` checks `unsafe_reason()` and enters AwaitSample. A new raw event
permits Ready, then Queued. `can_send()` rechecks safety, expiry and generation at
delivery; `sent()` starts AwaitEcho only after transport delivery. Correlated
Response leads to AwaitReport; post-send matching Notification permits Following
(reported match, not physical-control verification). ACK cannot satisfy the echo
deadline. `fault()` disables and invalidates queued work. `enable(false)` clears
reported-match evidence and explicitly reports unverified fallback. There is no
RestoreNTC state, selected-physical-sensor diagnostic, or release operation in the November implementation. The December opt-in operation never claims restoration.

### Test scope

The C++ `ExternalTarget` is an in-memory transport, not a serial port. Additional
tests check no release/fallback frames after disable, expiry and reboot, persistent
fault/manual rearm, and the inability to distinguish republished stale HA floats.
They prove sender behavior only; they do not simulate or certify Samsung's physical
NTC recovery. Existing NASA/display/Non-NASA suites and schema/codegen tests must
also be run. Report pre-existing failures explicitly rather than claiming all tests
pass or silently excluding them. Product runtime code and default OFF state are
unchanged by this documentation/test investigation.

### Results on 2026-11-04

Native tests used the existing LLVM-MinGW g++ runner with an in-memory target;
Python tests used ESPHome 2026.10.1. No serial/network HVAC transport was used.

| Test | Result |
| --- | --- |
| External temperature | PASS, 25 groups (21 existing plus four recovery-boundary groups) |
| NASA | PASS, exit 0 |
| NASA display | PASS, exit 0 |
| Maintained Non-NASA queue | PASS, exit 0 |
| Python schema, documentation YAML generation and climate modes | PASS, 26/26 |
| Legacy `main_test_non_nasa.cpp` | FAIL to compile, existing `Temperature` versus integer comparisons and obsolete API use, beginning at line 100. Neither that test nor the production Non-NASA code was changed. |

### Legacy baseline verification

The legacy test was rerun on both the feature checkout and an isolated source
snapshot extracted with `git archive main`; neither run used a hardware transport.
Local `main` and remote `main` were both
`01d5b23a8c72aaf3225bd06eca8c75223c224213` when checked. The feature HEAD before
this documentation/test commit was `7708675dc42f589a17e92ba3ed25e63a3eb6229c`.

`test/main_test_non_nasa.cpp` has identical contents in both branches (Git blob
`412c8f13a9f876a42f724aedbe39eb40fed6c8f0`). Both native compilation attempts
returned exit 1, beginning with the same invalid `Temperature`/`int` comparison
at line 100, followed by equivalent comparisons at lines 101-103. The legacy test
was neither skipped nor modified. Its API migration is separate from PR #406.

All maintained tests listed above pass. The broader condition **all existing tests
pass is not satisfied** because the legacy suite already fails on `main`.
This baseline blocker must be resolved separately without weakening its assertions.
Native runs also retain the six existing format-security
warnings in the test logging path. No firmware build is necessary for this patch:
only Markdown and native regression assertions changed; no production behavior changed.
