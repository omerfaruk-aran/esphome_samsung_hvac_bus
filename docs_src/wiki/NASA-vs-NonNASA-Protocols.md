Samsung utilizes two distinct protocols for communication between its HVAC systems: **NASA** and **NonNASA**. These protocols dictate how information is exchanged between indoor and outdoor units. Understanding these protocols can help with troubleshooting and configuring your setup correctly.

## NASA Protocol

The **NASA protocol** is the newer communication standard Samsung uses in its modern HVAC systems. It is designed to be more flexible and capable of transporting more data compared to the older NonNASA protocol. It uses keys and values for each piece of data, allowing a more structured and detailed way to exchange information between units.

For instance, to retrieve room temperature data, you would need to know the specific key and wait for it to be transmitted. This protocol allows more advanced communication between units and supports a wider range of data types such as enums, integers, long values, and byte arrays.

For more technical details, check out the documentation by [Foxhill67](https://wiki.myehs.eu/wiki/NASA_Protocol) which offers an in-depth breakdown of this protocol.

### Key Characteristics:
- **Advanced Key-Value Pairing:** Transports variables using a unique key and associated value.
- **Supports Multiple Data Types:** Allows for the use of Enums, Integers, Longs, and Bytes.
- **More Data Capacity:** Transfers larger and more detailed sets of data.

## NonNASA Protocol

The **NonNASA protocol** is the older standard that Samsung HVAC systems used. It is more basic and primarily designed to transport essential data between the air conditioner units. Although simpler, it still shares some structural characteristics with the NASA protocol, like the usage of start and end bytes for each message.

If you're looking for a more detailed explanation of the NonNASA protocol, take a look at the efforts made by [DannyDeGaspari](https://github.com/DannyDeGaspari/Samsung-HVAC-buscontrol), who has documented the protocol from the wall controller's perspective. What has been worked out about the messages between indoor and outdoor units is collected in the [NonNASA Protocol Notes](NonNASA-Protocol-Notes.md).

### Key Characteristics:
- **Simple Data Transport:** Designed for straightforward communication of basic air conditioner data.
- **Fewer Data Types Supported:** Primarily supports basic values like temperatures, modes, and error codes.
- **Limited Data Capacity:** Transfers fewer types of data compared to NASA.

### Presets on NonNASA units (read-only)

NonNASA indoor units report whether **WindFree**, **Quiet** or **Fast** is active (message `23`, seen on AR09RXWXCWKNEU units). When the matching preset is enabled for the device, the climate entity shows it:

```yaml
capabilities:
  presets:
    windfree: true
    quiet: true
    fast: true
```

- **This is read-only.** No bus command is known that sets these modes on a NonNASA unit. Set them with the remote; the preset follows when the next message `23` arrives (about every 14 seconds on the tested units). Selecting one of these presets in Home Assistant does not change the unit: a warning is logged and the entity returns to the preset the unit really has with its next status message.
- The `name` and `value` configured for a preset are respected. On NonNASA units the `value` is only an identifier, since the unit reports the preset itself and not a number.
- A preset that the unit reports but that is not enabled for the device is shown as no preset, without a warning.
- Only one preset can be shown: WindFree wins over Quiet, Quiet over Fast. The remote's Comfort option sets the same bit as Quiet.
- If the unit stops sending message `23` for 60 seconds, the preset is cleared on the next `20` status message.

[SmartThings WindFree test in issue #384](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/issues/384#issuecomment-8250760751): on an AR12RXWXCWKNEU single split in cooling, switching WindFree through the Wi-Fi module changed only the observed WindFree status bits (`23` byte 4 and `24` byte 10, both bit `0x10`); no new F1/F2 control frame was found. The same status bits were observed on AR09RXWXCWKNEU / AJ080RCJ4EG multi-split units. This supports read-only reporting on those models; it does not establish that every Non-NASA unit lacks a bus command. The IR remote or a supported Wi-Fi control path can be used to set the mode separately.

### Higher-resolution temperatures on NonNASA units

On supported indoor units, message `2F` reports room, evaporator inlet and evaporator outlet temperatures with 0.1 °C resolution. Valid readings from this message take priority over the whole-degree readings in message `20`.

- If a valid reading for a particular sensor has not arrived for 60 seconds, that sensor falls back to message `20` until valid `2F` data returns.
- Invalid values are ignored independently for each sensor.
- The target temperature still comes from message `20`; units that never send `2F` retain their existing behaviour.

**Setpoint step:** higher-resolution measured temperatures do not imply fractional setpoint control. In [issue #361](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/issues/361#issuecomment-8250706669), SmartThings accepted 21.5, 22.5, 23.5 and 24.5 °C on an AR09RXWXCWKNEU / AJ080RCJ4EG in heating, but both the SmartThings readback and the F1/F2 `20` setpoint were rounded to 22, 23, 24 and 25 °C. 19.4 and 19.6 °C became 19 and 20 °C. The `2f` working target moved in whole-degree steps despite its 0.1 °C resolution. Keep a 1 °C target step for the existing Non-NASA control path; `visual.temperature_step` changes the UI, not the underlying command encoding. A model-specific capture showing a genuine fractional setpoint is still needed before adding support.

### Suggested options on NonNASA units

Several NonNASA options are off by default, because not every unit has what they need. The component watches the bus and, next to the list of discovered devices in the log (and in the configuration report shown when a log connection opens), names the options that this system could use, each with the line to add under `samsung_ac:`. An option that is already on is not mentioned.

| Suggestion | Shown when |
|---|---|
| `non_nasa_energy_counter: true` | The outdoor unit's own energy counter (message `c5`) has been seen to go up. |
| `non_nasa_mains_voltage: auto` | The currently selected power source is a fresh `f3` report (including explicit configuration or automatic fallback) and a plausible mains estimate from the DC link has been received within the last five minutes. A valid estimate requires recent `f3` current, 200–420 V DC and 180–280 V estimated AC. Experimental; not a direct mains measurement. |
| `non_nasa_power_split: capacity` | Two or more indoor units report the capacity they ask for (message `40`). Experimental. |

The suggestions change nothing by themselves.

### Power and energy on NonNASA units

NonNASA outdoor units report their power in different messages, and some do not report it at all. The source is chosen with `non_nasa_power_source` (default `auto`):

| Source | What it is |
|---|---|
| `cmd8d` | The power message of units that send one. |
| `cmda5` | The unit's own input power in W, renewed once a minute (seen on an AJ080RCJ4EG multi-split, which never sends `8d`). |
| `cmdf3` | **An estimate**: the mains current of message `f3` times `non_nasa_mains_voltage` (default 230 V), reduced at low load (see below). |

- With `auto` the first of `cmd8d`, `cmda5`, `cmdf3` that the unit sends is used. If that message stops for 3 minutes, the next one takes over; energy keeps counting on the same counter, so nothing is counted twice.
- The `cmdf3` figure is not a measured power. Checked against a sub-meter on an AJ080RCJ4EG multi split and an AR12RXWXCWKX single split: the `f3` current is the mains current within 0.1 A from 2.7 to 11.4 A, and from 3 A up current times mains voltage is the real power within 3 %. At low load these units do not correct their power factor and only part of current times voltage is real power: about 0.72 at 2.2 A (eleven hours on one unit) and 0.80 at 2.3 A (another user's unit against a whole-house meter). The estimate uses 0.72 up to 2.2 A and a straight line from there to the full product at 2.8 A. Over a night at 2.2 A the plain product was 35 % above the unit's own energy counter, the corrected figure within 5 %. Other models may switch at another current: compare with a meter before you rely on it.
- Some single splits count their own energy: message `c5` byte 6 is the energy used since the unit was switched on, in steps of 0.1 kWh, the figure that the remote's Usage option shows (seen with AR12RXWXCWKNEU indoor units, where the display read 4.5 with the byte at 45, and reported for a second unit). With `non_nasa_energy_counter: true` (off by default, until more models have confirmed the counter; while it is off the log says once, at `INFO`, when a unit's counter is seen to rise, so you know the option may work for you), where a unit's counter is seen to rise, the energy sensor follows it: at each step it is set to the counter, and between two steps the power fills in, by no more than one step. The power sensor is not changed. A unit that sends `c5` all zero (the AJ080RCJ4EG multi split does) keeps the integrated power, as does every unit without the option. The counter covers the outdoor unit only and starts again at 0 when the unit is switched off; the energy sensor keeps its total. A step from 255 to 0 is taken as the one-byte counter running over and counted as a step. If `c5` stops for three minutes the integrated power counts alone again, and when it comes back the first step only marks the start, so nothing is counted twice. After a restart of the ESP the energy sensor starts at 0, as it does without the counter.
- Set `non_nasa_mains_voltage` to your usual mains voltage: the estimate scales with it (230 V reads 5 % low at 242 V).
- `non_nasa_mains_voltage: auto` is an experimental, opt-in estimate from the DC link of the inverter (`f3` byte 9, or `f4` byte 6 on units that leave it 0 in `f3`). The measured ratio was approximately 1.35 stopped and 1.30 running on two 230 V units. Reported estimates of about 244–246 V were compared with a sub-meter typically showing 241–242 V; this is not a calibrated mains meter. The estimate is smoothed over five minutes and exposed as numeric custom sensor `0xF3F0`. Only DC link samples of 200–420 V which imply 180–280 V AC are accepted; the estimate expires after five minutes without a valid sample (the next `f3` reports unknown and uses the fixed 230 V default). `f4` also needs recent `f3` current for the running/stopped estimate. Do not use automatic estimation for unvalidated supply types; the numeric option and default behavior remain unchanged.
- Some units (seen on single splits with AR12RXWXCWKNEU indoor units) send an `8d` that holds the indoor unit's state instead of power (byte 4 power and mode, bytes 7-8 room temperature), no `a5`, and no voltage in `f3`. `auto` recognises that `8d` and leaves it out, so such a unit reports from `f3`. The fan-only state bit (0x08) is also excluded from automatic power-source selection; see [#458](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/issues/458). [Gioway verified the fix on an AR09NXWSAURNEU](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/issues/458#issuecomment-8248118131): the first non-zero F3 arrived 39 seconds after the last fan-mode 8D, with 0.5 A immediately shown in Home Assistant. The original received frames are now a regression fixture. If a unit shows power readings that make no sense, name the source with `non_nasa_power_source` (for example `cmdf3` on the affected single split).


### NonNASA filter maintenance

On supported indoor units, `filter_warning` reports the filter sign from `Cmd20` and `filter_reset` exposes a button to clear the filter counter. Add these to the existing indoor device entry:

```yaml
samsung_ac:
  devices:
    - address: "00"
      filter_warning:
        name: "Filter warning"
      filter_reset:
        name: "Reset filter"
```

A filter reset is only sent after the unit has reported its state. The reset command carries the known power, mode, temperature, fan and swing settings and is acknowledged by the unit's `Cmd54` response. The reset has been tested while off, in fan mode and [during heating on an AR09NXWSAURNEU](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/pull/445#issuecomment-8248304383). During the heating test (Turbo fan, 60 Hz compressor), the counter changed from 3.0 h to 0.0 h without changing the operating settings or stopping the compressor. Clearing an active warning and resetting during cooling still need model-specific confirmation. Clean the filter as required before resetting the counter. See [the protocol notes](NonNASA-Protocol-Notes.md) for the message details.

### Inverter voltage on NonNASA units

The inverter voltage sensor reports DC-link voltage, not AC mains voltage. On models such as RC071DHXEA, `CmdF3` contains a small status value in the voltage field instead of a valid voltage; values below 100 V in that field are ignored, allowing the `CmdF4` fallback. `CmdF4` may report a much lower actual voltage when the inverter discharges in standby. This does not change the mains-voltage setting used to estimate power.

### Power per indoor unit (multi split, an estimate)

**Experimental, opt-in (disabled by default).** No known NonNASA message carries the consumption of one indoor unit. `non_nasa_power_split` divides the reported power of the outdoor unit over the indoor units that are switched on and publishes each unit's estimated share in W as custom sensor `0xFFF0` of that unit. At each power update with fresh indoor states the shares add up to the reported outdoor power. The outdoor total is unchanged, and may itself be estimated (e.g. CmdF3). Do not use these room-level estimates as independent electricity measurements or add them to the outdoor total in Home Assistant's Energy dashboard. Three methods are available:

| `non_nasa_power_split` | Weight of an indoor unit | From |
|---|---|---|
| `capacity` | The capacity it asks of the outdoor unit | `40`: byte 9 times 16/16, 11/16 or 9/16 by the level in byte 11 |
| `valve` | Steps its expansion valve is open beyond 80, its resting position | `f1`, valve A to D for address `00` to `03` |
| `heat` | Coil temperature (mean of pipe in and pipe out) against room temperature, times fan speed | `2f` (or `20`), `23` |

- While a unit that is on has not reported a fresh, supported weight (including unknown capacity levels), or no unit has a weight (the compressor runs on after the last unit is satisfied), the power is divided evenly over the units that are on. With every unit off, the standby power is divided evenly over all.
- `valve` assumes that the pipes are connected in order (port A to the unit with address `00`, and so on). That was found on one system (AJ080RCJ4EG) by running one unit at a time; on another model or with pipes connected in another order it may not hold. It also assumes that a closed valve rests at 80 steps: a log of an AJ036JCJ5CH/AA shows all valves at 480 at rest, where this strategy would not work. Check it the same way before relying on `valve`: custom sensors `0xF104` to `0xF10A` show the four valves. An address above `03` has no valve here and makes the split even.
- A unit that has been silent for two minutes no longer takes part and its share is set to 0, even if the next power message has not arrived. The remaining shares are recalculated on the next power update. When the outdoor unit stops reporting its power for two minutes, every share is set to 0, so an integration sensor stops accumulating from the last known power. Energy during gaps is not a measurement.
- Supported topology: one outdoor unit per Non-NASA bus; the first address that reports power is selected until it times out. Valve weights must come from that same outdoor address. Multiple independent outdoor units on one bus are not supported for power allocation.
- For the energy per unit put an ESPHome `integration` sensor on the custom sensor (see `example.yaml`).

One night of heating on an AJ080RCJ4EG with four AR09RXWXCWKNEU (12 h 23 min, 6.81 kWh by `a5`), replayed with each of the three; share of each unit in the energy the weights could assign:

| | Unit 1 | Unit 2 | Unit 3 | Unit 4 | Energy while no unit had a weight |
|---|---|---|---|---|---|
| `capacity` | 60 % | 10 % | 26 % | 3 % | 1.45 kWh |
| `valve` | 62 % | 10 % | 25 % | 3 % | 0.44 kWh |
| `heat` | 48 % | 6 % | 42 % | 4 % | 0.33 kWh |

`capacity` and `valve` agree within 3 to 8 points in every hour, which is no independent confirmation: the outdoor unit sets the valves from the requests. `heat` moves 12 points from unit 1 to unit 3 and differs from `capacity` by 17 to 36 points in single hours. Which is nearest to the truth is not known: it would take a measurement per room (airflow and air temperature in and out). The three algorithms were replayed against logged heating data on this model and exercised by automated regression tests, not verified against independent room-level measurements. Live C++ firmware and cooling results from other Non-NASA installations are welcome.
