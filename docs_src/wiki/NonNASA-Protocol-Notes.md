What is known about the older Samsung F1/F2 protocol ("Non-NASA"), beyond what the `samsung_ac`
component decodes. Samsung does not document it. Everything marked *inferred* was worked out from
bus logs of two systems made in 2019, heating and cooling, in December 2026:

- a multi split: an AJ080RCJ4EG outdoor unit with four AR09RXWXCWKNEU indoor units,
- a single split: an AR12RXWXCWKNEU indoor unit on an AR12RXWXCWKX outdoor unit. The tables below
  describe the multi split; [Single split](#single-split) says what differs.

The logs are short ones from one day and one of twelve hours without a gap from the night after
(1.17 million messages, outdoor air at 3 to 7 °C; no defrost and no cooling near the target
occurred). Both systems run behind one MID sub-meter, which was read alongside, see
[Checked against a sub-meter](#checked-against-a-sub-meter). Treat it as a starting point and
check it against your own logs. Corrections are welcome.

What Samsung's own service software says about the same fields is in
[Field definitions of the service software](#field-definitions-of-the-service-software).

## Frames

9600 baud, 8E1. Every message has 14 bytes:

| Byte | Meaning |
|------|---------|
| 0 | `0x32` start |
| 1 | source address |
| 2 | destination address |
| 3 | command |
| 4 to 11 | data |
| 12 | checksum: XOR of bytes 1 to 11 |
| 13 | `0x34` end |

Byte numbers below are these frame positions. The same framing is used on the F3/F4 bus of wired
remotes, at 2400 baud and with other commands, see
[DannyDeGaspari/Samsung-HVAC-buscontrol](https://github.com/DannyDeGaspari/Samsung-HVAC-buscontrol).

Addresses seen: `c8` outdoor unit, `00` to `03` indoor units, `d0` the controller address this
component registers as, `cc` a second board of the outdoor unit (see below), `ad` and `f0` only as
destinations of outdoor broadcasts.

To log whole frames, set `debug_log_messages_raw: true` under `samsung_ac:` with the `samsung_ac`
log level at `DEBUG`. The decoded log (`debug_log_messages`) hides bytes the component does not use.

## Indoor unit to outdoor unit

| Cmd | Period | Content |
|-----|--------|---------|
| `20` | 1.4 s | State. Decoded by `samsung_ac`: 4 set temperature + 55, 5 room temperature + 55, 6 pipe in + 55, 7 swing (bits 7 to 3) and fan (bits 2 to 0), 8 power (bit 7) and mode, 11 pipe out + 55. *Inferred:* byte 9 bits `0x0c` are set while the unit asks for heating or cooling; bit `0x10` is the filter alarm (cleared the second "filter reset" was pressed on the remote; the wired-remote protocol linked above has the same bit in its status reply). |
| `23` | 14 s | *Inferred:* byte 7 = fan speed in 10 rpm (matches the exact value in `1c` page 5). Byte 4 bit `0x10` = WindFree active (appeared 9 s after WindFree was switched on with the remote, gone 12 s after it was switched off). Byte 4 bit `0x20` = Quiet; the remote's Comfort option sets the same bit and also the fan to low. Byte 4 bits `0x03` both set = Fast (the fan value in `20` is then 7, which `samsung_ac` calls Turbo). Fast and Quiet were set with the remote while heating, WindFree while cooling; each seen in two tests. Byte 11 always `03`. |
| `24` | 14 s | *Inferred:* byte 9 = relative humidity in % at the unit's own sensor. It keeps the water content of the air when only the temperature of the sensor changes: a unit read 38 at 24.4 °C before a cooling run and 46 at 21.6 °C half an hour after it (45 expected for the same air), and rose from 38 to 48 while the run cooled its sensor to 16 °C. A hygrometer showed 52 % in a room where the unit read 43 to 44 at 25.7 °C (the same air at 25.7 °C has about 44 %). So the number belongs to the temperature in `2f`, not to the room at large. Not yet compared with a hygrometer at the intake of the unit. Byte 10 bit `0x10` was set while WindFree was on, like the bit in `23`. |
| `25` | 14 s | Byte 8 is `03` or `00`: `00` only on two units that were on without asking for heat during one start of the compressor, `03` on every unit in all later logs, also on units that were off. Unknown. |
| `2d` | 14 s | All zero. |
| `2f` | 14 s | *Inferred, checked against `20`:* 16-bit values in 0.1 °C: bytes 4-5 the unit's own working target (set temperature + 3 °C while heating, on every unit of both systems, switched on or off: set 26 gives 29.0; the set temperature itself while cooling; 40.0 while Fast was on), 6-7 room temperature, 8-9 pipe in, 10-11 pipe out. |
| `40` | 14 s | *Inferred:* the capacity the unit asks of the outdoor unit. Byte 9 = capacity of the unit in its present mode in steps of about 0.117 kW (400 BTU/h): `1b` (27) heating and `15` (21) cooling on units rated 3.2 and 2.5 kW, `1e` (30) in both modes on a unit rated 3.5 kW, `0d` (13) cooling with WindFree. Byte 11: bit `0x40` always set; the low three bits are the level of the request, 0 while the unit asks nothing or gets nothing yet (it turns 7 or 5 about 15 s after the compressor starts). In heating, against the working target of `2f`: 7 while the room is below it (kept up to 0.4 K above it), and for the first five minutes after the unit is switched on whatever the temperature; 5 from the target to 1.5 K above it; 4 from 1.5 to 1.8 K above it; 0 from 1.8 K above, and 5 again once the room has fallen back to the target. One night gave about a hundred such cycles on the four units of the multi split, every threshold within 0.2 K. In cooling 3 (seen with the room 2.3 K or more above the target, on both systems). The outdoor unit counts the whole capacity for 7 and 3, 11/16 of it for 5 and 9/16 for 4: 32, 22 and 18 in `f3` byte 5 for a 3.2 kW unit, and the sum for several units (44 for two at 5, 76 for one at 7 and two at 5, 128 for four at 7). Values 1, 2 and 6 were not seen. Bytes 4 and 8 always `20` and `60`. |
| `ef` | 14 s | Constant `ff 09 de`. |
| `1c` | 14 s | Pages, byte 4 = page 0 to 8, one page per message, so each page comes every two minutes. Page 5: bytes 5-6 fan speed in rpm. Page 2: bytes 5 to 7 a number that differs per unit (7232249, 7232382, 7232603 and 7232798 here: serial numbers?). *Inferred:* page 2 bytes 9-10 = filter counter: 10000 on all four units while all four showed the filter alarm, 0 eight minutes after "filter reset" on the remote of one unit and 5 nineteen minutes after that (16 minutes after two more resets). One count is 0.1 hour of running: the counter rises by 5 for every 30 minutes that the unit is on (single split: six hours without a miss; three units of the multi split after a reset), and on another owner's AR09NXWSAURNEU it read 5570 while the SmartThings app showed 557 h for that unit. The filter alarm comes on at 10000, so after 1000 hours. *Inferred:* pages 7 and 8 hold five 16-bit values that read as decimal digits `0161`, `0559` and `0201` (page 7 bytes 5-6, 7-8, 9-10; page 8 bytes 5-6 and 10-11). E161 (mixed operation: a unit asks for the opposite mode), E559 (indoor unit stopped by an outdoor error) and E201 (communication tracking failed) are Samsung error codes, so this is probably the unit's error history; it did not change during the tests, and which slot is the newest is not known. Pages 1, 3 and 4 are constant and the same on all units (see `21`), 0 and 6 are zero. |
| `21` | 14 s | Pages, byte 7 = page `40` to `48`, bytes 8 to 11 the data. Constant and the same on all units: pages `40` to `43` hold `93 4a 82 08 11 0c 75 ae 92 17 29 70 51 4d 0a 00`, page `48` `00 7e 00 00`, the rest zero. Pages `41` to `43` are the product option code, see [Identification](#identification). |
| `28` | 14 s | Pages, byte 4 = page 0 to 3. *Inferred:* pages 0 and 1 carry three option codes of the unit in turn, half a code on each page; page 2 its rated capacity in cooling and in heating. The component writes both to the log, see [Identification](#identification). |

## Outdoor unit to indoor units

The outdoor unit sends each of these every 5 s, alternating between two indoor addresses.

| Cmd | Content |
|-----|---------|
| `c0` | Decoded by `samsung_ac` for its log: 4 operation mode, 6 bit `0x80` four-way valve (on = heating) and bit `0x04` compressor, 8 outdoor temperature + 55, 10 discharge temperature + 55, 11 condenser temperature + 55. The component reads temperatures above 72 °C as Fahrenheit and prints negative ones as 250 and up; take the byte minus 55. *Inferred:* in byte 4, bit `0x80` = at least one indoor unit is switched on (it dropped for the seconds in which all four were off), bit `0x02` = compressor running, bit `0x08` always set: `88` standby, `8a` running. The four-way valve stays energised for about a minute after a stop in heating. |
| `c1` | 8 compressor sump temperature + 55. |
| `c3` | *Inferred:* byte 7 = target speed of the outdoor fan in 10 rpm. `37`, `3e` and `41` (550, 620, 650) were each followed by the fan speed of `f0` settling within 10 rpm of it, `00` by the fan stopping. Other bytes zero. |
| `a5` | *Inferred:* bytes 8-9 = input power of the outdoor unit in W, averaged over the minute before: the value is renewed once a minute, about ten seconds past the minute, and read 2 W four seconds after a start, when the current already stood for 180 W. Seen: 0 while stopped, 382 and 488 at 20 Hz, about 1500 at 41 Hz, about 2900 at 68 Hz. It matches the mean current of `f3` over that minute times the mains voltage within a few percent from about 3 A up and is lower at low load, and it agrees with a sub-meter (see [Checked against a sub-meter](#checked-against-a-sub-meter)). Bytes 4 to 7 `ff`. |
| `f0` | Decoded by `samsung_ac`: 4 protection flags (bit `0x20` defrost), 5 to 7 order, target and current compressor frequency in Hz, 10 error code. *Inferred:* the error code has 16 bits, bytes 10-11 (see [Errors](#errors)). The order is what the control wants, the target what the inverter is told: the target follows the order step by step, and on the single split it leaves out a band (see [Single split](#single-split)). Byte 8 = outdoor fan speed in 10 rpm (ramps 0 to 650 at a start; the component keeps only its two lowest bits). Byte 9 bit `0x40` = four-way valve: it changed within 2 s of the valve bit in `c0` all six times. |
| `f1` | Four 16-bit expansion valve positions in steps, A to D. *Inferred:* valve A to D serve indoor address 00 to 03; 480 while initialising, 170 for a room that heats, 80 for an idle room. |
| `f2` | Bytes 4-5: position of a fifth expansion valve (E) in steps: 480 at rest, 0 while the compressor runs. Board `cc` drives it (see below). The outdoor unit here has four ports. |
| `f3` | 4 maximum frequency in Hz, 5 total capacity request in 0.1 kW, 8 input current of the unit in 0.1 A (the mains current: within 0.1 A of a sub-meter from 2.7 to 11.4 A), 9 DC link voltage in 2 V, about 1.3 times the mains voltage (see [Checked against a sub-meter](#checked-against-a-sub-meter) for both). The component's power value for this message is ten times too low (see #434). *Inferred:* byte 5 is the sum of what the indoor units ask (see `40`), and the maximum frequency goes with it, about 16 Hz plus 13 Hz per kW: 39 to 41 Hz for 1.8 kW, 45 to 46 for 2.2 kW, 55 to 57 for 3.2 kW, 69 for 4.0 kW, 73 to 74 for 4.4 kW, and 90 from 6.2 kW up, while stopped and for the first minutes of a run; 60 with one unit cooling. The compressor slowed down when it fell below the running frequency. Byte 6 = stage: 1 stopped, 2 starting (from about 20 s before the start and for at least the first minute), 4 running normally. Byte 10: high nibble counts 0 to 4, low nibble is a value for indoor unit 0 to 3 in turn: 10 while that unit is idle, 8 or 7 while it heats. Byte 7 moves slowly between 125 and 133, also while stopped. Unknown. |
| `f5` | *Inferred:* the outdoor unit reads out its parameter memory: byte 4 = address, one higher every 2.5 s (all 256 in eleven minutes), byte 5 and byte 11 = the content of two tables at that address. Static: 82 addresses were seen more than once, always with the same content. Values such as 60 and 90, the frequency limits seen in `f3`, are in there. |
| `f8` | To the indoor units and to `f0`: five constant pages, byte 4 = page 1 to 5. Identification codes; page 5 holds the four bytes that board `cc` reports about itself in `19`. |
| `c2`, `c5`, `ef` | Constant. |
| `c6` | To `d0`: lets a registered controller send its commands (used by `samsung_ac`). |
| `d1` | To `ad`, constant. |

Message `8d` (power, used by `samsung_ac`) never appeared on the multi split. The single split sends an `8d` with other content, see [Single split](#single-split).

## Board `cc`

A second board in the outdoor unit. `cc` and `c8` exchange `0f` to `12` and `15` to `1b` every 5 s.
All *inferred*:

| Cmd | From | Content |
|-----|------|---------|
| `12` | `cc` | Three 16-bit valve positions in steps: expansion valves C, D and E. The first two show the same numbers as C and D in `f1`, a few seconds earlier (52, 238, 425, 480 while valve C initialised); the third is the valve of `f2`. So this board drives those three valves; A and B are on the main board. `0x2000` is added to a value while that valve is initialised (closed, then reopened), one valve after the other. |
| `12` | `c8` | The positions the main board asks for, in the same order: 480 480 480 at rest, 80 80 0 while heating, `ff` in all bytes once after each stop. |
| `16` | `cc` | Four 16-bit temperatures in 0.1 °C. A unit set to Fahrenheit seems to send them in 0.1 °F: an AJ036JCJ5CH/AA at rest showed 472 to 495 in `16` and `17` with 11 °C outside (8.5 to 9.7 °C if read as °F). One log; the component reads them as °C. |
| `17`, `18` | `cc` | Four more: `17` bytes 6 to 11 and `18` bytes 4-5 (`fe0c` = no sensor in the other places). Two temperatures per port: the main board repeats all eight in `0f` and `10` as pairs, one of `17`/`18` with one of `16`. While heating at full load the `16` values were 52 to 67 °C and the `17`/`18` values 42 to 46 °C, next to 44 to 47 °C on the indoor pipes, which fits the gas pipe (`16`) and the liquid pipe (`17`/`18`) of each port. Order, from the pairs and from the liquid pipe that fell fastest after one indoor unit stopped heating: port A = `18` bytes 4-5 with `16` bytes 10-11, B = `17` bytes 10-11 with `16` bytes 8-9, C = `17` bytes 8-9 with `16` bytes 6-7, D = `17` bytes 6-7 with `16` bytes 4-5. Ports A, B and D are backed by such an event (units 00, 01 and 03 stopped in turn, about 11 to 15 °C in 75 s), port C follows by elimination. |
| `0f`, `10` | `c8` | The eight temperatures above in whole degrees + 55, in bytes 5, 7, 9 and 11: `0f` = liquid A, gas A, liquid B, gas B; `10` = liquid C, gas C, liquid D, gas D. |
| `19` | `c8` | Byte 9 follows the current of `f3` in 0.1 A while it rises (31 to 67 matched it at ten points) and keeps its highest value when the current falls: probably the peak current since the start. 0 while stopped. Byte 4 is `40` in the messages that carry it and `41` in the others. |
| `11`, `1b` | `c8` | Constant. |
| `15`, `19`, `1b` | `cc` | Constant. `19` = `00 03 00 00 82 10 8a 15`, the identification that `f8` page 5 repeats. |

## Dialects seen so far

The readings do not sit in the same place on every model, and the differences do not follow one
switch: each message varies on its own. So the component decides per reading, from what a unit
actually sends, and does not guess a protocol version from the model. What has been seen:

| System | Power | Current | DC link voltage | `8d` | Energy counter `c5` | Other |
|---|---|---|---|---|---|---|
| Units the first decoder was written for | `8d` | `8d` | `8d` | power | not known | |
| Multi split AJ080RCJ4EG, 4 x AR09RXWXCWKNEU | `a5` | `f3` byte 8 | `f3` byte 9 | not sent | stays 0 | board `cc` with port temperatures |
| Single split AR12RXWXCWKNEU / AR12RXWXCWKX | estimate from `f3` | `f3` byte 8 | `f4` byte 6 (`f3` byte 9 is 0) | temperatures | counts | one valve in `f1` |
| Multi split AJ036JCJ5CH/AA, five ports, set to Fahrenheit (from one posted log) | not seen | `f3` byte 8 | `f3` byte 9 | not seen | not seen | board `cc`; set temperature in °F; valves rest at 480 steps, not 80; capacity codes 35 and 45 in `40` |
| Single split AR09NXWSAURNEU (reported) | estimate from `f3` | `f3` byte 8 | `f4` byte 6 (`f3` byte 9 is 0) | temperatures | counts | no humidity in `24`; filter reset confirmed off, fan and [heating](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/pull/445#issuecomment-8248304383); [fan-to-heat power recovery verified](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/issues/458#issuecomment-8248118131) |
| Single split, outdoor RC071DHXEA, indoor 7.1 kW (reported) | estimate from `f3` | `f3` byte 8 | `f4` byte 6 (`f3` byte 9 is a flag: 0 in standby, 1 while the inverter is powered) | temperatures | 0 in a short run | `2f` carries the same pipe temperature twice; no humidity in `24`; inverter disconnected in standby |

Frames of the systems in this table, with the values they give, are kept in `test/non_nasa_units/`
and replayed by the tests. Frames of other models are welcome: the README in that folder says how
to add a file. The component logs the option codes, the rated capacity and the software versions of
the units at start-up (see Identification): together they are the best label for a system so far.

## Single split

Seen on the second system (indoor unit at address `00`, outdoor unit `c8`): thirteen minutes of
cooling at 44 to 72 Hz, eleven hours of heating at 43 to 47 Hz, two hours at up to 81 Hz, several
stops and starts, and one stop with an error. The messages above apply, with these differences.
All of it is *inferred* from those logs; what was checked against something outside the bus says so.

- No board `cc`, so no port temperatures, and no `a5`. The unit reports its energy in `c5` instead.
- The outdoor unit sends each message every 12.4 s instead of every 5 s.
- `f3` byte 9 (voltage) stays 0, also while the compressor runs; the DC link voltage is in `f4`.
  Current and maximum frequency are as above. Byte 6 (stage) is 0 stopped, 1 from the request
  until about two minutes after the compressor started, 2 running; bit `0x20` is added while
  cooling and bit `0x04` while an error is active.
- The compressor never ran between 48 and 54 Hz. With the order in `f0` byte 5 at 48 to 52 the
  target and the speed stayed at 47 (1938 messages, nearly seven hours of one night); when the
  order reached 55 the speed went from 47 to 55 in one step. Orders up to 47 and from 55 up were
  followed exactly. The order is renewed every 62 s.
- `f1` holds one valve: bytes 4-5 its position (480 at rest, 77 to 175 while heating, 234 to 241
  while cooling), byte 6 the compressor frequency in Hz (the same number as `f0` byte 7).
- `c1` repeats the valve position in bytes 4-5; byte 8 (sump temperature) is `ff`: no sensor.
- The four-way valve was released about two minutes after the compressor stopped in heating.

Messages of the outdoor unit that the multi split never sent, and one that it sends empty:

| Cmd | Content |
|---|---|
| `c5` | Byte 6 = the energy the unit has used since it was switched on, in steps of 0.1 kWh: the figure that the remote's Usage option puts on the display. *Checked against the display:* it showed 4.5 with the byte at 45, and 0.2 with the byte at 2 the day before. The count goes on through stops of the compressor and through a change from cooling to heating, and is back at 0 within 9 s of the unit being switched off or stopping with an error. Against the sub-meter it runs a little low, by about what the indoor unit and the electronics take. The multi split sends `c5` all zero. |
| `8d` | To `00` and, every half second, to `f0`: the indoor unit's state back. Byte 4 = byte 8 of `20` (power and mode: `81`, `82`, `01`, `02`, `22` were seen), byte 5 = fan (low three bits of `20` byte 7), bytes 7-8 = room temperature and bytes 9-10 = pipe out temperature, 16 bits in 0.1 °C, equal to `2f`; zero while the unit is off and for up to two minutes after it is switched on. Bytes 6 and 11 were 0 in all 89 000 messages. Another user reports the same message on other single splits (#434). Read as power figures it gives random numbers. |
| `f4` | Byte 6 = DC link voltage in 2 V: 318 to 336 V while stopped, 300 to 332 V while running, the same ratio to the mains voltage as `f3` byte 9 of the multi split (*checked against the meter's voltage*). Byte 4 minus 55 is probably the temperature of the inverter heat sink (the service manual lists such a sensor): 1 to 2 K above the outdoor temperature after ten minutes or more at rest, 4 K above it at 2.2 A, 7 to 8 K at 3 to 4.2 A. Byte 7 is a current in whole amperes; not understood at low speed. |
| `82` | Two pages in turn, byte 4 = 1 or 2. Page 1 bytes 5 and 6 = the frequency ordered from the compressor (`f0` byte 5). Page 2 zero. |
| `88` | The error that is active: bytes 5-6 the code, byte 7 the address of the unit that raised it (see [Errors](#errors)). All zero otherwise. |
| `f5` | The parameter readout of the multi split (byte 4 address, bytes 5 and 11 content) with more in it: byte 10 = highest input current since the compressor started, in 0.1 A (it followed `f3` byte 8 upwards, was never below it and went to 0 at the stop), like `19` byte 9 of the multi split. |
| `80`, `a9`, `c2` | Change in steps around every start and stop of the compressor (`80` byte 7: `00`, `10`, `20`, `30`, `50` through a start; byte 8: `02`, `03`, `05` over about three minutes after a stop, and the compressor restarted 27 s after the `05` three times out of three, so `03` is probably the restart lock). Not understood further. |
| `8f`, `db` | `8f` is zero until the first cooling run after switch-on and then holds three temperatures of the indoor unit, taken at the request and 3 min 20 s later; `db` appears only when the unit is switched off. Not understood. |
| `e6`, `c9` | Constant: software codes with dates, and the option codes of the indoor unit in the layout of its `28`. |

None of `80`, `82`, `88`, `8d`, `8f`, `a9`, `c9`, `e6`, `f4` and `db` occurred once in the logs of
the multi split.

## Errors

*Inferred* from one stop of the single split with E554 on its display (the service manual calls
E554 "gas leak error"). These fields were set in the log taken a moment after the stop and clear
again in the next one, 26 minutes later, with the unit switched off. In all other logs of both
systems (25 000 `f0` messages) bytes 10 and 11 of `f0` are 0.

| Where | What |
|---|---|
| `f0` bytes 10-11 | `02 2a` = 554: the code as a 16-bit number, the digits the display shows after the E. Byte 10 alone reads 2. This is the only `f0` with an error logged so far; `samsung_ac` keeps byte 10 alone while byte 11 is zero for backward compatibility. That heuristic cannot distinguish 16-bit codes 256, 512 and 768 from legacy codes 1, 2 and 3. |
| `88` | Bytes 5-6 `02 2a`, byte 7 `c8`, the address of the outdoor unit. |
| `21` page `45` (from the indoor unit) | Bytes 8-9 `02 2a`. |
| `c0` byte 5 | Bit `0x10`. |
| `c2` byte 8 | Bit `0x80`. |
| `80` byte 5 and `f3` byte 6 | `06`: the stage with bit `0x04`. |
| `1c` pages 7 and 8 | The code enters the history as `05 54`, in decimal digits. |

## Identification

What the units say about themselves. The component writes the option codes and the rated capacity
of each indoor unit to the log at level `INFO`, once, when it has read them (they come round every
two minutes), and again if they change:

```
Indoor unit 01: product option code 011C05-17EA29-271920-3715D4
Indoor unit 01: rated capacity 2.5 kW cooling, 3.2 kW heating
Indoor unit 01: software 934A of 2018-02-01, revision 0
Outdoor unit c8: main software 2080A of 2019-03-14
```

The software lines follow the field definitions of the service software (`21` sub-page 0 of an
indoor unit, `f8` pages 1 and 2 of an outdoor unit). The year is one hex digit on the bus and is
counted from 2010: 7 and 9 on units built in 2017 and 2019, `d` and `e` (2023, 2024) in a log of an
AJ036JCJ5CH/AA posted in 2025. A field that does not read as a date is not logged (the inverter
page of the two systems above).

Nothing is published to Home Assistant. *Inferred* from the logs, apart from the product option
code, which the service manual confirms.

- **Option codes**: `28` pages 0 and 1, `21` pages `41` to `43` and `1c` page 3 of an indoor unit,
  and `c9` of the single split's outdoor unit (which repeats the codes of its indoor unit). A
  Samsung option code has 24 digits in four groups that begin with 0, 1, 2 and 3. The bus leaves
  those four digits out and packs the other twenty into ten bytes, two digits to a byte, the low
  nibble first: `11 0c 75 ae 92` `17 29 70 51 4d` is 011C05-17EA29-271920-3715D4. *Checked against
  the service manual:* that is the product option code it lists for the AR09RXWXCWK (the AR12 unit
  sends 011805-15EA6B-272323-3717D4; the manual has 011C05 as its first group, the other three
  groups are the same). In `28` byte 4 is the page, bytes 5 to 9 hold half a code (page 0 the
  first half, page 1 the second) and byte 11 says which of three codes it is: 1 the product option
  code, 2 and 3 two more. Those two are `ff` (never written) on the four units of the multi split,
  and 020000-100000-200001-300079 and 035947-104A45-200000-300001 on the single split's unit.
  Codes that begin with 02 are installation options in Samsung's manuals.
- **Rated capacity**: `28` page 2, byte 6 in cooling and byte 8 in heating, in 0.1 kW: `19` and
  `20` (2.5 and 3.2 kW) on the AR09 units, `23` and `23` (3.5 and 3.5 kW) on the AR12 unit, which
  are the figures of their nameplates. Bytes 9 to 11 are `0e 0e 06` on both models. `28` page 3 is
  zero on the AR09 units and `4a 45 59 47` (the letters JEYG) on the AR12 unit.
- **Software codes and dates**. `e6` of the single split's outdoor unit holds, twice, a type, a
  two-byte code and three bytes that read as a date: `01` `93 1a` `17 11 06` and `03` `72 3c`
  `17 11 17`. Its `f8` holds the same two dates packed into two bytes, the last digit of the year
  and the month in the first and the day in the second: `7b 06` and `7b 17`. Read the same way,
  `f8` of the multi split says 2019-03-14 (`93 14`), 2019-01-03 (`91 03`) and 2018-10-15 (`8a 15`,
  after the code `82 10`: the bytes that board `cc` sends in `19`). None of these is later than
  2019, the year on both nameplates, and every month and day exists, which is why they are taken
  for dates. The indoor units have the same shapes in `1c` page 1 (`01` `93 4a` `08 02 08`), `21`
  page `40` (`93 4a` `82 08`, the packed form of the same) and `1c` page 4 (`02` `01 6a`
  `20 08 25`); there the reading is less sure.
- **A number per indoor unit**: `1c` page 2 bytes 5 to 7 (7232249, 7232382, 7232603 and 7232798 on
  four units bought together, 7230646 on the single split). It is not the serial number on the
  label.

## Checked against a sub-meter

Both systems run behind one MID sub-meter (W, VA, var, A, V, power factor, energy in steps of
0.1 kWh). It was read 19 times in two hours while the bus was logged, the single split heating
alone at 340 to 1040 W and then the multi split alone, rising to 2.8 kW, and again before and
after a night of 11 h 40 min with both systems heating. The mains voltage was 240.6 to 245.5 V.

- **Current** (`f3` byte 8): equal to the meter within about 0.1 A at sixteen readings from 2.7 to
  11.4 A, on both units.
- **DC link voltage** (`f3` byte 9, `f4` byte 6): 1.35 times the mains voltage while the compressor
  is stopped (322 to 330 V on both units) and about 1.30 times while it runs. Running, single
  readings scatter by 3 % either way, so they have to be averaged. Divided by those factors and
  averaged over five minutes, it stayed within 0.5 % of the meter's voltage.
- **`a5`** (multi split) lags by up to a minute, so it cannot be compared with single readings
  while the load changes. Over the night it adds up to 6.38 kWh.
- **`c5`** (single split) counted 4.37 kWh in the same night. Together 10.75 kWh against 11.1 kWh
  on the meter; the 0.35 kWh that are missing are 30 W through the night, which is what the meter
  shows with both systems at rest (23 to 31 W, 0.5 A, power factor 0.2) while both units report
  no current and no power.
- **Power from the current.** From 3.0 to 4.3 A, current times mains voltage was within 2.5 % of
  the meter (thirteen readings), and `a5` of the multi split is 1.01 to 1.03 of it from 3.5 to
  7 A. At low load it is less: with the single split at 1.9 and 2.1 A on the bus the meter showed
  0.74 and 0.76 of current times voltage, its own counter gives 0.69 through eleven hours at
  2.2 A (0.65 to 0.75 for single steps of 0.1 kWh), and `a5` gave 0.80 in the few minutes the
  multi split spent near 2.5 A. The likely reason is that the units do not correct their power
  factor at low load (the meter's reactive power changed in exactly those readings); not
  confirmed with a true RMS meter. Nothing steady was measured between 2.3 and 3.0 A.

## Controller to indoor unit

`samsung_ac` sends `b0` from `d0` when the outdoor unit grants it with `c6`: 4 swing, 5 room
temperature, 6 set temperature (bits 4 to 0) and fan (bits 7 to 5), 7 mode, 8 power, 9 `21`.

*Reported, not yet tried on the units here:* a `b0` with the unit's current state and bit `0x20`
set in byte 7 resets the filter counter. On an AR09NXWSAURNEU that was running, the unit answered
with `54`, the counter in `1c` page 2 went back to 0 and mode, set temperature and fan stayed as
they were (discussion #78). `samsung_ac` does not send this bit. Not tested with the unit off.

Not found on the bus:

- **Display light, beep, auto clean and Single user.** Toggling them with the remote changed nothing in any message (Single user: one short log).
- **Usage.** On a multi-split the remote's Usage option shows the hours a unit has run since it was
  switched on (0.4, then 0.5). Pressing it changed nothing on the bus, and no message counts that way.
  On the single split it shows kWh, the number in `c5` (see [Single split](#single-split)).
- **A command for WindFree, quiet or sleep.** The state of WindFree is visible (`23`), a command to
  set it is not known. The `a0` command of wired remotes (link above) has the same layout as `b0`
  and carries sleep, quiet, filter reset and blade position bits (the filter reset bit works in `b0`, see above); #384 reports that `b0` with extra bits is acknowledged but leaves WindFree unchanged.
  [A follow-up SmartThings capture](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/issues/384#issuecomment-8250760751) on AR12RXWXCWKNEU cooling confirmed the IR-observed WindFree flags: `23` byte 4 and `24` byte 10 both change from `00` to `10`. No new command or control field appeared on F1/F2. The same flags were seen on the AR09RXWXCWKNEU / AJ080RCJ4EG multi split. This supports a read-only capability on the tested systems, not a protocol-wide impossibility proof.
- **Fractional setpoints.** [SmartThings measurements on AR09RXWXCWKNEU / AJ080RCJ4EG](https://github.com/omerfaruk-aran/esphome_samsung_hvac_bus/issues/361#issuecomment-8250706669) in heating: 21.5, 22.5, 23.5 and 24.5 °C became 22, 23, 24 and 25 °C in both cloud readback and `20` byte 4; 19.4 became 19, 19.6 became 20. The working target in `2f` bytes 4–5 had 0.1 °C resolution but reported 25.0, 26.0, 27.0, 28.0, 22.0 and 23.0 °C respectively. The controller in this case was SmartThings, not the ESP bridge. Do not treat fractional UI steps or the working-target field as evidence for a fractional F1/F2 setpoint command. Other models remain unverified.

Pressing any button on the infrared remote makes the unit take over the remote's whole state (set
temperature, fan, mode), so a remote can undo changes made over the bus.

## Field definitions of the service software

This section lists what the fields of the Non-NASA messages mean according to Samsung's own service
software, next to what has been seen on real systems. The sections above are written from bus logs.

### Where this comes from

[S-NET Pro 1.5.3 (2019)](https://www.samsunghvac.com/Software-Downloads/SNET-Pro), the service program for the older RS485 protocol, ships one rule file per
product family. Each file names the fields of every message bit by bit. The lists below paraphrase protocol field definitions in the byte numbering used on this page (byte 0 is the start byte `32`, the data
are bytes 4 to 11). Nothing here was copied from a running unit unless a line says so.

How sure each line is:

- **seen**: the field behaves as described in logs of an AJ080RCJ4EG multi split with four
  AR09RXWXCWKNEU or of an AR12RXWXCWKNEU single split (one night of each, about 1.2 million frames).
- **defined**: the rule files say so; not checked against a unit.
- **differs**: the rule files say so, the units above do something else.

The program does not detect a dialect. A technician picks the product family by hand, and the same
message number can hold different fields in different families. Families that matter for split and
multi split units on F1/F2: *RAC Inverter 485*, *Single Inverter*, *Single Inverter (2011)*,
*Single Non-Inverter*, *FJM*, *FJM+*, *FJM2*, *Super FJM*. The indoor unit messages are shared by
all of them. Units from 2019 mix these definitions (the single split above has the `f3` of *RAC
Inverter 485* and the `f4` of *Single Inverter (2011)*) and send messages that no rule file has
(`8d`, `a5`, `c5`). That is why this component decides per reading and not per family.

Temperatures written as "minus 55" are one byte holding the temperature in °C plus 55.

### Indoor unit

#### `20` state

| Byte | Field | Status |
|---|---|---|
| 4 | bit `80`: the unit is set to Fahrenheit; low 7 bits: set temperature, minus 55 in Celsius, as it is in Fahrenheit | seen: Celsius on our units; `c6` and `d6` (70 °F, 86 °F) in a log of an AJ036JCJ5CH/AA, where room and pipe temperatures in bytes 5 to 7 stay in Celsius |
| 5 | room temperature, minus 55 | seen |
| 6 | indoor coil inlet, minus 55 | seen |
| 7 | upper 5 bits: swing, 26 vertical, 27 horizontal, 28 both, 31 stopped; low 3 bits: fan, 0 auto, 2 low, 4 middle, 5 high, 6 "fresh" (natural wind) | seen |
| 8 | mask: `80` on, `40` high load, `20` auto, `10` defrost, `08` fan, `04` dry, `02` cool, `01` heat | seen: `81` heat, `82` cool, `84` dry, `a2` auto while cooling; `10` and `40` not seen |
| 9 | load mask: `80` start delay released, `40` master, `20` shortened time, `10` filter, `08` and `04` compressor wanted, `02` four-way valve, `01` outdoor fan | seen: `0c` while the room calls for heat or cold; `10` on exactly the units that showed the filter sign |
| 10 | indoor error mask: `80` coil outlet sensor, `40` loading failure, `20` expansion valve stuck open, `10` float switch, `08` communication, `04` fan, `02` coil sensor, `01` room sensor | defined (always 0 in the logs) |
| 11 | indoor coil outlet, minus 55 | seen |

#### `21` unit information

Byte 7, low 6 bits, is a sub-page; the unit cycles through them.

| Sub-page | Field | Status |
|---|---|---|
| any | byte 4: protection and setting flags, low 3 bits: control level (which controller has priority); byte 6: group address (two nibbles) | defined |
| 0 | software of the indoor unit: bytes 8-9 database code; byte 10 high nibble year, low nibble month; byte 11 upper 5 bits day, low 3 bits revision | seen as data: all five AR..RXWX units send `93 4a 82 08` (year 8, month 2, day 1) |
| 1, 2, 3 | product option code, two digits per byte with the low nibble first | seen, see Identification in the protocol notes |
| 3 | byte 10: kind of indoor unit: 10-19 wall mounted, 30-39 1-way, 40-49 2-way, 50 4-way, 60-69 duct, 70-79 ceiling, 80-89 console | defined |
| 4 | bytes 8-9: software options K1 to K12, one bit each | defined |
| 5 | bytes 8-9: error code of the indoor unit | defined (0 in the logs) |
| 9, 10, 11, 12 | serial number, four characters per sub-page | defined; the units above send sub-pages 0 to 8 only |

#### `40` capacity

| Byte | Field | Status |
|---|---|---|
| 4-5 | low 13 bits: expansion valve of the indoor unit | defined (units without one send 0) |
| 9 | capacity code; the rule files give kW = code / 8.6 | seen: 27 (3.1 kW) on AR09, 30 (3.5 kW) on AR12, 61 (7.1 kW) on a unit rated 7.1 kW; the code falls in WindFree cooling |
| 10 | discharge air temperature of the indoor unit | defined |
| 11 | low nibble: heat demand of the room ("delta Q") | seen: 7 or 3 full demand, 5 and 4 reduced, 0 none |

#### `28` installation option, `1c` history, `2f` temperatures

- `28`: byte 11 is the kind of option code (2 = installation option), byte 4 the page; pages 0 and 1
  hold the digits, two per byte with the low nibble first. *seen*
- `1c`: byte 4 is the page. Page 7: error history 1 to 3 in bytes 5-6, 7-8, 9-10. Page 8: error
  history 4 in bytes 5-6 and 5 in bytes 10-11. *seen* (the codes are decimal numbers in BCD, `05 54`
  is E554)
- `2f`: the rule files name only bytes 8-9, "coil middle", in 0.1 °C. *seen*: bytes 6-7 room,
  8-9 and 10-11 two coil temperatures in 0.1 °C.

### Outdoor unit

#### `c0`, `c1`, `c3`

| Message | Byte | Field | Status |
|---|---|---|---|
| `c0` | 4 | low 2 bits: 0 stopped, 1 cooling, 2 heating | seen |
| `c0` | 5 | error mask: `01` outdoor sensor, `02` discharge sensor, `04` condenser sensor, more bits per family | defined |
| `c0` | 6 | loads: `80` four-way valve, `20` hot gas valve, `04` compressor | seen (`80`, `04`) |
| `c0` | 8 | outdoor temperature, minus 55 | seen |
| `c0` | 9 | condenser middle, minus 55 (*RAC Inverter 485*) | defined |
| `c0` | 10 | discharge temperature, minus 55 | seen |
| `c0` | 11 | condenser outlet, minus 55 | seen |
| `c1` | 4-5 | expansion valve | defined |
| `c1` | 8 | compressor sump or overload protector temperature, minus 55 | seen on the multi split; the single split sends `ff` |
| `c1` | 9 | suction temperature, minus 55 (*RAC Inverter 485*) | defined |
| `c1` | 10, 11 | low and high pressure in 0.1 kgf/cm², the high one plus 16 (*RAC Inverter 485*) | defined |
| `c3` | 7 | outdoor fan step | defined |
| `c3` | 8 | second outdoor fan in 10 rpm (*RAC Inverter 485*) | defined |

#### `f0` inverter state

| Byte | Field | Status |
|---|---|---|
| 4 | protection control: `80` freeze, `40` overload (heating), `20` defrost, `10` discharge temperature, `08` total current | defined (no protection event in the logs) |
| 5, 6, 7 | ordered, target and current compressor frequency in Hz | seen |
| 8 | outdoor fan in 10 rpm | seen |
| 9 | `80` power factor correction on, `40` four-way valve; next 2 bits: outdoor fan off, low, high | seen: `40` in heating; `80` never set on either system |
| 10-11 | error code, 16 bit | seen (E554 as `02 2a`) |

#### `f1`, `f2`, `f3`, `f4`

| Message | Byte | Field | Status |
|---|---|---|---|
| `f1` | 4-5, 6-7, 8-9, 10-11 | expansion valves 1 to 4 in steps | seen (multi split: ports A to D; single split: the first only) |
| `f2` | 4-5 | a fifth expansion valve (*FJM2*) | defined |
| `f2` | 5, 6, 7, 10 | condenser temperature, discharge temperature, current in 0.1 A, overload protector (*RAC Inverter 485*) | defined |
| `f3` | 4 | highest frequency allowed for the running combination | seen |
| `f3` | 5 | sum of the capacity the indoor units ask for | seen |
| `f3` | 6 | upper 3 bits: frequency `80` held, `40` being lowered, `20` slowed; low 5 bits: operating state (below) | seen on the multi split: 1 stopped, 2 at start, 4 running. The single split shows 2 while running: its family numbers the states differently |
| `f3` | 7 | target discharge temperature, minus 55 | defined (the values are plausible in the logs) |
| `f3` | 8 | current in 0.1 A | seen, checked against a meter |
| `f3` | 9 | DC link voltage in 2 V (*FJM2*, *Single Inverter*); not defined for *RAC Inverter 485* | seen on the multi split; 0 on single splits, and a 0/1 flag on an RC071DHXEA |
| `f3` | 10 | counter of the three minute restart delay | seen changing on the multi split, always 0 on the single split |
| `f3` | 11 | `01` cold draft prevention off, `02` speed fan wanted | defined |
| `f4` | 4 | heat sink temperature, minus 55 (*Single Inverter (2011)*) | defined (the values are plausible on the single split) |
| `f4` | 5 | DC link voltage of three-phase units, 2 V per count plus 510 | defined |
| `f4` | 6 | DC link voltage in 2 V | seen on two single splits |
| `f4` | 7 | current in 0.1 A | differs: whole amperes on the single split |
| `f4` | 8-9 | high pressure | defined |

Operating states in `f3` byte 6 (*FJM2*): 0 start prohibited, 1 off, 2 safety start, 3 stasis,
4 normal, 5 defrost, 6 non-stop defrost, 7 pump down, 8 compressor down, 9 EER test, 10 line jig,
11 test operation, 12 remote test, 13 rated operation, 14 PC test, 15 pipe check, 16 refrigerant
charging, 17 refrigerant recovery.

#### `f8` software versions, `80`, `88`

- `f8`, byte 4 is the page. Page 1, main processor: bytes 5-6 upper 12 bits database code, next
  nibble a revision letter (0 = A); byte 7 year and month (one nibble each); byte 8 day (two
  digits); byte 10 capacity; byte 11 model group and refrigerant. Page 2, inverter processor: the
  same layout in bytes 5 to 8, and the date of the EEPROM data in bytes 10-11 (year, month, day).
  *seen as data*: the multi split sends `82 00 93 14` on page 1, read as code 2080 A of 2019-03-14;
  the single split `78 b0 7b 06`, code 1931 A of 2017-11-06. The inverter page did not read as a
  date on either unit.
- `80` (*Single Inverter (2011)*): byte 4 low 3 bits outdoor mode (0 stopped, 1 cooling, 2 heating),
  byte 5 operating state (0 off, 1 safety start, 2 normal, 3 oil balance, 4 oil recovery, 5 defrost,
  10 test operation, 11 refrigerant charging, 16 pump down stop, 21 non-stop defrost, 23 rated
  operation), byte 10 capacity. *defined*
- `88`: bytes 5-6 error code. *seen* on the single split while an error was active.

### Controller

The service program registers as controller `d0` and speaks to the outdoor unit `c8`:

| Frame (bytes 3 on) | Meaning |
|---|---|
| `d1 d2 00 ...` | register on the bus |
| `c6 00 d2 05 ...` | ask for control |
| `c6 00 00 ...` | answer to the outdoor unit's poll |
| `f3 01` to `f3 06` | ask for stored data (error history, report data); not used by this component |

Its command to an indoor unit is the `b0` this component sends:

| Byte | Field |
|---|---|
| 4 | `1f` |
| 5 | room temperature as the unit reports it in `20` byte 5 (an older code path sends `04`) |
| 6 | low 5 bits: set temperature; upper bits: fan, `00` auto, `40` low, `80` middle, `a0` high, `e0` natural wind |
| 7 | mode: 0 auto, 1 cool, 2 dry, 3 fan, 4 heat; 7, 15, 23, 31 and 79 are modes of ventilators |
| 8 | `f0` on, `c0` off, plus `04`, or `06` for an individual command |
| 9 | `21` |

The program has no command for Quiet, WindFree, the display or the filter reset. The filter reset
bit (`20` in byte 7) comes from the wired remote's protocol and was confirmed on hardware; see the
protocol notes.

The program can also write option codes into indoor units. Those messages are left out here on
purpose: a wrong option code misconfigures the unit.

## Readings available as custom sensors

`samsung_ac` publishes these readings as custom sensors (`custom_sensor:` with `message:`), under
the number `(command << 8) | byte`; the pages of `1c` use `0x1C00 | page << 4 | byte`. All are
*inferred* from the logs described above and from an AR12RXWXCWKNEU single split.

| Device | `message` | Reading |
|--------|-----------|---------|
| indoor | `0x4038` | Relative humidity at the unit's sensor in % (`24` byte 9). The number of the NASA humidity, so `room_humidity:` works too. Values above 100 are ignored; the scale is inferred, not calibrated. |
| indoor | `0x2307` | Fan speed of the indoor unit in rpm (`23` byte 7). |
| indoor | `0x4009` | Capacity of the unit in its present mode (`40` byte 9): 27 while heating and 21 while cooling on an AR09, 30 while heating on an AR12. |
| indoor | `0x400B` | Level of the capacity request (`40` byte 11, low bits): 0 nothing; heating 7 below the target, 5 and 4 close above it; cooling 3. The outdoor unit counts 7 and 3 as the whole capacity, 5 as 11/16 and 4 as 9/16 of it. |
| indoor | `0x1C29` | Filter run time in hours (`1c` page 2 bytes 9-10, 0.1 h per count). Stops at 1000 h, where the unit shows the filter sign; the filter reset sets it to 0. One page comes every two minutes. |
| indoor | `0x1C75`, `0x1C77`, `0x1C79`, `0x1C85`, `0x1C8A` | The five error codes the unit remembers (`1c` pages 7 and 8), as numbers: 554 for E554, 0 for an empty place. |
| outdoor `c8` | `0xF104`, `0xF106`, `0xF108`, `0xF10A` | Expansion valves A to D in steps (`f1`). |
| outdoor `c8` | `0xF305` | Capacity that all indoor units together ask for, in the unit of `0x4009` (`f3` byte 5). |
| indoor | `0x2008` | 1 while the unit reports a defrost (`20` byte 8 bit `10`). *defined* by the service software; no defrost has been logged yet. The bit is no longer read as part of the mode. |
| indoor | `0x2009` | 1 while the unit asks the compressor to run for it (`20` byte 9 bits `0c`): the room is below the target in heating, above it in cooling. *seen* |
| indoor | `0x200A` | Faults of the indoor unit as a bit mask (`20` byte 10): 1 room sensor, 2 pipe sensor, 4 fan, 8 communication, 16 float switch, 32 expansion valve open, 128 pipe out sensor. *defined*; 0 on every unit logged. |
| outdoor `c8` | `0xF008` | Legacy 0/1 flag from the low two bits of `f0` byte 8, retained for existing configurations; it is not a reliable running indicator. |
| outdoor `c8` | `0xF0F0` | Speed of the outdoor fan in rpm (`f0` byte 8, tens of rpm). *seen* (780 rpm while heating). Separate synthetic message number to preserve the legacy flag. |
| outdoor `c8` | `0xF009` | 1 while the four-way valve is switched (`f0` byte 9 bit `40`): heating, 0 in cooling and in a defrost. *seen* in heating and cooling. |
| outdoor `c8` | `0xF306` | Operating state of the outdoor unit (`f3` byte 6, low 5 bits): 0 start prohibited, 1 off, 2 safety start, 3 stasis, 4 normal operation, 5 defrost, 6 non-stop defrost, 7 pump down, 11 test operation, 15 pipe check, 16 refrigerant charging, 17 refrigerant recovery. *seen* 1, 2 and 4 on a multi split. The single split families do not define this byte: an AR12 shows 2 while it runs. Treat it as a raw diagnostic on other models, not a universal operating-state enumeration. |
| outdoor `c8` | `0xF3F0` | Experimental mains voltage estimated from the DC link, with `non_nasa_mains_voltage: auto` only. Unknown after five minutes without a valid reading (on next `f3`); the power calculation then falls back to 230 V. |
| board `cc` | `0x160A`, `0x1608`, `0x1606`, `0x1604` | Gas pipe temperature at port A, B, C, D in °C (`16`). |
| board `cc` | `0x1804`, `0x170A`, `0x1708`, `0x1706` | Liquid pipe temperature at port A, B, C, D in °C (`18`, `17`). A place without a sensor is not published. |

The voltage sensor of the outdoor unit (`outdoor_voltage`) shows the DC link of the inverter. A
single split that leaves it 0 in `f3` sends it in `f4` byte 6 (2 V per count), which is used as a fallback. An accepted power-carrying `8d` immediately takes precedence again. A value below 100 V in `f3` is not taken for a voltage either: one single split (outdoor RC071DHXEA) sends 0 there in standby and 1 from the start of the compressor until its inverter is switched off again, which looks like an "inverter powered" flag. That unit disconnects its inverter in standby: its `f4` reads 12 V after a long stop, 332 V from the moment the compressor starts, about 316 V at 2.5 A, and it stays near 330 V for at least a minute after the stop before the capacitors discharge (76 to 78 V was seen on the way down).
Board `cc` exists on multi splits only; add it as a device with `address: "cc"` to read its sensors.
