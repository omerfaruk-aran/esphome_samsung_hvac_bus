# Frames of real Non-NASA systems

Non-NASA units do not all speak the same dialect: the same reading sits in different messages on
different models (see "Dialects seen so far" in the wiki page NonNASA-Protocol-Notes). Each file
here holds frames logged on one real system and the values they must give. `test_non_nasa_units.sh`
replays every file, so a change made for one model cannot silently break another.

## Adding your system

1. Turn on raw logging (`debug_log_messages_raw: true`) and copy the frames of a minute or two while
   the unit runs. One frame of each kind is enough; frames of the unit switched off are welcome too.
2. Create `<outdoor model>.txt` in this folder: the header fields, then one frame per line.
3. Let the test print what the component reads from your frames:
   `sh test/build_and_run.sh test/main_test_non_nasa_units.cpp && ./test.exe --record test/non_nasa_units/<file>.txt`
4. Keep the values you can confirm (remote, thermometer, energy meter) and delete the others. If a
   value is wrong, that is the interesting part: say so in the pull request or issue.

The first lines logged at start-up that begin with `Indoor unit` (option codes and rated capacity)
identify the model and are useful in the description.

## Format

```
# A comment
outdoor: model of the outdoor unit (required)
indoor: model of the indoor units (required)
source: where the frames come from and when (required)
checked: what the values were compared with

32c800f43700a600016d0000c134
    c8 outdoor_voltage = 332
32c8008d82000000df00ca00d234
    c8 outdoor_power none
wait 60
```

- A line of 28 hex digits is a frame as logged. It must be valid (start, end, checksum).
- Indented lines under a frame are values that frame must publish: `<address> <name> = <value>`.
  `<address> <name> none` says the frame must not publish that value. Values a frame publishes
  that are not listed are not checked.
- `wait <seconds>` lets time pass before the next frame (for timeouts and energy).
- Names: `power`, `mode`, `fan`, `room_temperature`, `target_temperature`, `outdoor_temperature`,
  `eva_in_temperature`, `eva_out_temperature`, `error_code`, `outdoor_current` (in 0.1 A, before
  the sensor's default filter), `outdoor_voltage`, `outdoor_power`, `outdoor_energy`, and custom
  sensors by their number, such as `0x4038`.
- Each file runs in its own process with the default options.
