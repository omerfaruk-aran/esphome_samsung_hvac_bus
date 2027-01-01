This page contains helpful troubleshooting tips for resolving common issues that may arise during the installation and operation of the ESPHome Samsung HVAC integration.

## Common Issues and Solutions

### Wiring and Connectivity Problems

- **Check Your Wiring**  
  Ensure that all connections are securely fastened. Loose wires can cause communication failures. Double-check that you have connected the appropriate pins or cables to the outdoor unit (usually F1/F2), and not to the pins or cables meant for a remote control unit.

- **Test with Reversed F1/F2 Connections**  
  If communication is not working, try swapping the F1 and F2 connections to see if it resolves the issue.

### NASA: no frames received at the outdoor connection

For the AJ052TXJ3KG/EU, [issue #364](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/issues/364#issuecomment-8287368742) reports successful reception and basic active control of three AR60F indoor units at an indoor unit's F1/F2, using ESP32-H2 and M5Stack ATOMIC RS485 Base (A131) without MIM-B19N. The contributor corrected the initial report: there is no extra 10 kΩ pull-up in the tested build; the firmware keeps TX high when idle. The supplied passive capture is covered by the NASA replay tests. This does not establish that the original installation with MIM-B19N or other RS485 adapters is resolved. Check that the adapter is suitable for 3.3 V logic and releases the bus when idle; an automatic-direction adapter that remains in transmit mode can prevent reception. Consult the hardware documentation rather than assuming a particular bias or pull-up is suitable for every adapter. F1/F2 is the HVAC bus, not the Modbus A/B interface.

If a qualified technician confirms the installation's indoor F1/F2 connection is suitable, it can be an alternative reception point. Isolate power to the entire HVAC system before opening equipment or changing connections. Start by confirming passive reception and discovered addresses. Remove serial numbers, MAC addresses and other identifiers from shared logs.

### Baud Rate Mismatch

- **Adjust the Baud Rate**  
  Some older Samsung HVAC units use a lower baud rate (such as 2400 instead of the default 9600). Change the `baud_rate` setting in your YAML configuration if you suspect a baud rate mismatch.

### Serial Logging Conflicts

- **Disable Serial Logging**  
  For some boards, like NodeMCU, serial logging may interfere with RS485 communication. You can disable serial logging by adding `baud_rate: 0` to the logger section of your YAML file.

### Occasional Sending Packet Retries

If you use `flow_control_pin` and logs show occasional retries sending packets,
try adding `flow_control_tx_delay_ms: 2` under `samsung_ac`. This waits 2 ms after
enabling the transmit pin before sending. The allowed range is 0–100 ms, default 0 (no delay); the option
has no effect without a flow-control pin. It does not change the delay after sending.

### Non-NASA: reception works but control or power readings are missing

These symptoms may have different causes. [Issue #362](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/issues/362#issuecomment-8249891841) reports that some AJ-series multi-split units do not send a power-bearing `8d` frame at all. Update to the current component and use `non_nasa_power_source: auto` (default). It can select `a5` unit-reported input power or estimate from `f3` if `8d` is unavailable. See [Non-NASA power and energy](NASA-vs-NonNASA-Protocols.md#power-and-energy-on-nonnasa-units). The old repeated `Unsupported alt_mode 0` warning was also addressed by read-only preset handling.

If the unit still receives data but cannot be controlled, or repeatedly logs a controller registration request, capture a short raw bus log including registration and a single attempted control action. Include model numbers, ESP/RS485 hardware, ESPHome version and component revision. Power-source or preset fixes do not by themselves prove registration is resolved.

### Debugging Data Reception

- **Dump Incoming Data**  
  Add the following YAML configuration to the UART section of your YAML file to log all received RS485 data. This can help you determine if any data is being received and assist in troubleshooting:

  ```yaml
  uart:
    rx_pin: GPIO3
    baud_rate: 9600
  debug:
    uart:
      direction: BOTH
      after:
        delimiter: "\n"
      sequence:
        - lambda: UARTDebug::log_hex(direction, bytes, ' ');
  ```

### Live NASA Diagnostics

To opt in, merge this snippet into your existing YAML, keeping your `devices` and other settings.
Rebuild, then open the ESPHome logs through the native API and look for `NASA_DIAG` under `samsung_ac.diagnostics`.
The flag defaults to `false` and does not apply to Non-NASA frames.

```yaml
logger:
  level: DEBUG

samsung_ac:
  debug_log_diagnostics: true
```

This passive log reports accepted NASA frames as they arrive, including repeats. Up to 12 scalar fields per frame are logged; larger frames end with a fields_omitted count. Single structures are logged in bounded chunks. Enable this only for short captures because verbose logging can delay the component.
It sends no queries, creates no entities, and does not publish via component-specific MQTT debugging.
ESPHome can still forward these records if MQTT log forwarding is configured.
Legacy log options are independent: `debug_log_messages`, `debug_log_undefined_messages`, and `debug_log_messages_raw` can stay off.
`debug_log_messages_on_change` does not filter `NASA_DIAG`.

Use `dt` to distinguish notifications and responses from read, request, and write commands.
Empty ACK and NACK frames appear as `fields=0`.
A decoded field is a bus value, not proof of a physical measurement or command success.
Do not interpret unknown fields, raw-only values, or unverified markers as measurements.
Field availability and meaning can vary by model. Do not infer refrigerant charge, delivered capacity, or installation health from these logs.

#### Compare zones during a cooling cycle

With one indoor unit calling for cooling, compare records for each source address over several minutes:

- Compare the indoor setpoint (`0x4201`), room temperature (`0x4203`), and thermostat demand (`0x4028`).
  Demand is not the indoor unit's power state. The reported mode (`0x4002`) is distinct from the selected mode (`0x4001`).
  S-NET Pro 2 labels zero `Unknown` for reported mode and `Auto` for selected mode.
- Compare the two evaporator pipe temperatures (`0x4205`, `0x4206`). These are not air temperatures.
  S-NET Pro 2 hides outlet readings below `-41 °C`; the log still shows the decoded value and the raw bytes.
  A [capture from one EHS system](https://community.openenergymonitor.org/t/samsung-ashp-nasa-messages-updated-table/29510) shows `-50 °C` for a disconnected outlet sensor. Do not treat this as a universal rule.
- On the outdoor address, compare the operating state (`0x8001`), heating/cooling mode (`0x8003`), compressor frequency (`0x8238`), and reported power (`0x8413`).
  Compare readings over time rather than treating records from different addresses as simultaneous.

`0x8413` is reported electrical power in W. `0x8414` is reported accumulated energy in Wh, displayed in kWh. The observed update cadence does not establish an averaging window or which electrical loads are included.
The fields do not establish which loads are included, the power averaging interval, or the energy counter reset policy.
`0x4027` matches the filter warning on documented models. `0x4060` preset names depend on the model and controller.

For the source of the decoded values, see the [NASA protocol notes](nasa/samsung_nasa_protocol.md) and the [S-NET Pro 2 message dictionary](https://github.com/pantherale0/pysamsungnasa/blob/931280c03c37c15144d6952035462eb77d7be302/info/snet/NASA.ptc).

### NASA: unexpectedly high or low electrical power readings

The NASA `outdoor_instantaneous_power` sensor publishes the reported `0x8413` value in W; the integration does not calculate it from voltage and current. `outdoor_cumulative_energy` interprets `0x8414` as Wh and applies the default 0.001 multiplier for kWh. Home Assistant may display power in kW without changing the underlying measurement. The default current sensor (`0x8217`, CT1) is labelled compressor 1 current in the protocol dictionary; it is not established as the total AC supply current for every model. The default voltage (`0x24FC`) is not established as the corresponding line voltage for every model. In particular, a single-phase voltage × current × assumed power factor calculation is not a reliable reference for all VRF systems.

If values appear inconsistent (see [issue #465](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/issues/465)), first check the sensor units and any custom message IDs or filters. Collect a short [NASA diagnostics](#live-nasa-diagnostics) capture at two stable operating loads with timestamps and the relevant outdoor address. Capture `0x8411`–`0x8416`, `0x8217`, `0x24FC`, `0x82DB` and `0x823B` if present. Enable raw logging temporarily if fields are omitted from diagnostics. Compare the power readings and change in cumulative energy over the same interval with a suitable external meter if available. Remove identifying information before sharing logs.

Do not apply a universal correction factor based only on the current and voltage readings. A model-specific scaling issue remains possible, but needs bus data and a reliable reference measurement before changing the default mapping or units.

### NASA Service Telemetry in Home Assistant

Set `samsung_ac.telemetry: true` in your existing YAML to add these read-only diagnostic entities for configured NASA indoor and outdoor addresses.
This works with `debug_log_diagnostics` off and sends no queries.
Entities have no value until their unit reports a valid reading. A model may not report every field.
New numeric entities publish at most once every 10 seconds. Explicitly configured sensors take precedence. This does not change legacy sensor message bindings.

- Indoor expansion valve position (`0x4217`, `0x4218`) uses the original counts, not a percentage of valve opening.
- Outdoor expansion valve position (`0x8229`–`0x822D`) uses original counts per channel. A channel number does not identify a room or indoor address.
- Indoor room sensor selection (`0x4076`) reports the configured source: indoor unit or wired controller. This does not change which temperature the integration uses.
- Hot-gas valve 1 drive (`0x8017`) reports an on/off signal, not physical valve position. Values other than `0` and `1` remain unmapped.
- Outdoor liquid line temperature (`0x821C`) uses tenths of a degree Celsius on the bus.
- Outdoor high and low pressures (`0x8206`, `0x8208`) use tenths of `kgf/cm²` on the bus, with no offset. They are not absolute-pressure or refrigerant-charge estimates.
- Outdoor test completion (`0x8046`) says whether the test completed, not whether it passed.
- Outdoor overload detection (`0x82F5`) shows the high-byte count and low-byte status as text. The status values have no assigned meanings.
- Indoor error history (`0x461E`) shows the last five-slot snapshot received in a valid indoor response or notification.
  The slots appear as three-digit hexadecimal codes in payload order, as displayed by Samsung S-NET Pro 2.
  The history does not identify empty slots, when errors occurred, or whether any error is active. Use `telemetry: true` for the text entity; `0x461E` is a structure and should not be configured as a numeric or binary custom sensor.

`NASA_DIAG` still preserves the raw values, including unrecognized states and the full error-history payload.
Automatic EEV and liquid-line entities use the display ranges from Samsung S-NET Pro 2: 0–3000 indoor counts, 0–10000 outdoor counts, and −41 to 150 °C.
These ranges are display rules, not fault thresholds.

## Identifying Indoor Device Addresses

- **Monitor for Discovered Devices**  
  Make sure your ESP device is successfully receiving packets. Check for log messages indicating discovered indoor addresses (e.g., `indoor: 20.00.00, 20.00.01`). If you don’t see these messages, there may be a problem with your hardware connections or configuration.

## Still Having Problems?

If none of the above steps resolve your issue, please consider the following:

- **Recheck Your Hardware Installation:** Verify that all connections and components are correctly assembled.
- **Refer to the [FAQ](Frequently-Asked-Questions-(FAQ).md) Page:** Review the FAQ for answers to common questions and additional guidance.

If you’re still experiencing issues, feel free to open a discussion in our [GitHub Discussions](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/discussions) for further assistance.

---

By following these troubleshooting steps, you should be able to resolve most issues encountered with the ESPHome Samsung HVAC integration.

