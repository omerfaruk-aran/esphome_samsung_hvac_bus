// Regression tests for the power of Non-NASA outdoor units: Cmd8D where the unit sends it,
// otherwise CmdA5 (the unit's own figure in W) and CmdF3 (an estimate from the inverter current),
// and for the energy counter that some units send in CmdC5.
// Frames marked "logged" come from an AJ080RCJ4EG multi-split, which never sends Cmd8D, and from
// the outdoor unit of a single split (indoor AR12RXWXCWKNEU), whose Cmd8D holds no power.
#include "test_stuff.h"
#include "../components/samsung_ac/protocol_non_nasa.h"
#include <cmath>

using namespace std;
using namespace esphome::samsung_ac;

static string frame(uint8_t src, uint8_t dst, uint8_t cmd, vector<uint8_t> payload)
{
    vector<uint8_t> data{0x32, src, dst, cmd};
    data.insert(data.end(), payload.begin(), payload.end());
    uint8_t crc = data[1];
    for (int i = 2; i < 12; i++)
        crc ^= data[i];
    data.push_back(crc);
    data.push_back(0x34);
    return bytes_to_hex(data);
}

static bool near(float a, float b) { return fabs(a - b) < 0.01f; }

static const uint32_t TIMEOUT_MS = 180000;

// logged: 41 Hz, capacity 3.2 kW, 6.7 A, DC link 318 V
static string f3(uint8_t src) { return frame(src, 0x01, 0xf3, {0x26, 0x12, 0x04, 0x80, 0x43, 0x9f, 0x4a, 0x00}); }
// logged: 1609 W
static string a5(uint8_t src) { return frame(src, 0x00, 0xa5, {0xff, 0xff, 0xff, 0xff, 0x06, 0x49, 0x00, 0x00}); }
// Cmd8D with power: current 100 (raw), voltage 60 (raw): 10 A (raw current), 120 V, 120 W
static string cmd8d(uint8_t src) { return frame(src, 0x00, 0x8d, {0, 0, 0, 0, 100, 0, 60, 0}); }

static void reset(uint32_t now)
{
    non_nasa_power_source = NonNasaPowerSource::Auto;
    non_nasa_mains_voltage = 230.0f;
    non_nasa_mains_voltage_auto = false;
    non_nasa_power_split = NonNasaPowerSplit::Off;
    esphome::test_millis_value = now;
}

// Messages of indoor units for the power split
static string cmd20(uint8_t src, bool on)
{
    return frame(src, 0xc8, 0x20, {22 + 55, 21 + 55, 30 + 55, 0xf8, (uint8_t)(on ? 0x82 : 0x02), 0, 0, 30 + 55});
}
static string cmd40(uint8_t src, uint8_t capacity, uint8_t level)
{
    return frame(src, 0xc8, 0x40, {0x20, 0, 0, 0, 0x60, capacity, 0, (uint8_t)(0x40 | level)});
}
static string cmd23(uint8_t src, uint8_t rpm_tens) { return frame(src, 0xc8, 0x23, {0, 0, 0, rpm_tens, 0, 0, 0, 3}); }
static string cmd2f(uint8_t src, uint16_t room, uint16_t pipe_in, uint16_t pipe_out) // 0.1 degrees
{
    return frame(src, 0xc8, 0x2f, {0, 0, (uint8_t)(room >> 8), (uint8_t)room, (uint8_t)(pipe_in >> 8), (uint8_t)pipe_in,
                                   (uint8_t)(pipe_out >> 8), (uint8_t)pipe_out});
}
static string f1(uint8_t src, uint16_t a, uint16_t b, uint16_t c, uint16_t d)
{
    return frame(src, 0x00, 0xf1, {(uint8_t)(a >> 8), (uint8_t)a, (uint8_t)(b >> 8), (uint8_t)b, (uint8_t)(c >> 8), (uint8_t)c,
                                   (uint8_t)(d >> 8), (uint8_t)d});
}

static float share(DebugTarget &target, const string &address)
{
    const string key = address + "/65520"; // 0xFFF0
    assert(target.last_custom_sensor_values.count(key) == 1);
    return target.last_custom_sensor_values[key];
}

// non_nasa_power_split divides the outdoor power (CmdA5: 1609 W) over the indoor units. The outdoor
// address is one that no other test uses, so that their energy counters start at zero.
static void test_power_split()
{
    cout << "test_power_split" << endl;
    const float total = 1609.0f;
    DebugTarget target;
    reset(1000);

    // Units 00 to 02 are on, 03 is off
    for (uint8_t unit = 0; unit < 4; unit++)
        test_process_data(cmd20(unit, unit != 3), target);

    // Without the option nothing is published
    test_process_data(a5(0xca), target);
    assert(target.last_custom_sensor_values.count("00/65520") == 0);

    // capacity: before every running unit has sent Cmd40 the power is divided evenly over them
    non_nasa_power_split = NonNasaPowerSplit::Capacity;
    // Opt-out must not collect hidden data that is only used by the opt-in feature.
    test_process_data(a5(0xca), target);
    assert(target.last_custom_sensor_values.count("00/65520") == 0);
    for (uint8_t unit = 0; unit < 4; unit++)
        test_process_data(cmd20(unit, unit != 3), target);
    test_process_data(cmd40(0x00, 27, 7), target);
    test_process_data(a5(0xca), target);
    assert(near(share(target, "00"), total / 3) && near(share(target, "02"), total / 3) && share(target, "03") == 0.0f);
    // 27 at level 7 (all), 27 at level 5 (11/16), level 0 (nothing)
    test_process_data(cmd40(0x01, 27, 5), target);
    test_process_data(cmd40(0x02, 27, 0), target);
    test_process_data(a5(0xca), target);
    const float sum = 27.0f + 27.0f * 11 / 16;
    assert(near(share(target, "00"), total * 27.0f / sum));
    assert(near(share(target, "01"), total * (27.0f * 11 / 16) / sum));
    assert(share(target, "02") == 0.0f && share(target, "03") == 0.0f);
    assert(near(share(target, "00") + share(target, "01") + share(target, "02") + share(target, "03"), total));
    // An undecoded request level must not be treated as a full-capacity demand.
    test_process_data(cmd40(0x01, 27, 6), target);
    test_process_data(a5(0xca), target);
    assert(near(share(target, "00"), total / 3) && near(share(target, "01"), total / 3));

    // No unit asks for anything while the compressor runs on: evenly over the units that are on
    test_process_data(cmd40(0x00, 27, 0), target);
    test_process_data(cmd40(0x01, 27, 0), target);
    test_process_data(a5(0xca), target);
    assert(near(share(target, "01"), total / 3) && share(target, "03") == 0.0f);

    // valve: steps beyond the resting 80; valve D belongs to a unit that is off
    non_nasa_power_split = NonNasaPowerSplit::Valve;
    test_process_data(f1(0xca, 170, 260, 80, 480), target);
    // A valve frame from another outdoor address must not change the selected source.
    test_process_data(f1(0xc7, 480, 80, 80, 80), target);
    test_process_data(a5(0xca), target);
    assert(near(share(target, "00"), total / 3) && near(share(target, "01"), total * 2 / 3));
    assert(share(target, "02") == 0.0f && share(target, "03") == 0.0f);

    // heat: coil against room, times fan speed. 00: 16 K at 850 rpm, 01: 10 K at 500 rpm, 02: fan stopped
    non_nasa_power_split = NonNasaPowerSplit::Heat;
    test_process_data(cmd2f(0x00, 220, 400, 360), target);
    test_process_data(cmd23(0x00, 85), target);
    test_process_data(cmd2f(0x01, 200, 300, 300), target);
    test_process_data(cmd23(0x01, 50), target);
    test_process_data(cmd2f(0x02, 210, 250, 250), target);
    test_process_data(cmd23(0x02, 0), target);
    test_process_data(a5(0xca), target);
    assert(near(share(target, "00"), total * 13600 / 18600) && near(share(target, "01"), total * 5000 / 18600));
    assert(share(target, "02") == 0.0f);

    // Cooling: the absolute temperature difference has the same scaling.
    test_process_data(cmd2f(0x00, 220, 40, 80), target);
    test_process_data(cmd2f(0x01, 200, 100, 100), target);
    test_process_data(a5(0xca), target);
    assert(near(share(target, "00"), total * 13600 / 18600));
    assert(near(share(target, "01"), total * 5000 / 18600));

    // A partial Cmd2F with a missing pipe reading must not block the complete Cmd20 fallback.
    esphome::test_millis_value += 61000;
    test_process_data(cmd2f(0x00, 220, 0xfe0c, 80), target);
    for (uint8_t unit = 0; unit < 4; unit++)
        test_process_data(cmd20(unit, unit != 3), target);
    test_process_data(cmd2f(0x01, 200, 100, 100), target);
    test_process_data(cmd23(0x00, 85), target);
    test_process_data(cmd23(0x01, 50), target);
    test_process_data(cmd23(0x02, 0), target);
    test_process_data(a5(0xca), target);
    // Cmd20 has room 21, two pipes at 30, hence a 9 K difference at 850 rpm.
    assert(near(share(target, "00"), total * 7650 / 12650));
    assert(near(share(target, "01"), total * 5000 / 12650));

    // Every unit off: the standby power is divided evenly over all
    for (uint8_t unit = 0; unit < 4; unit++)
        test_process_data(cmd20(unit, false), target);
    test_process_data(a5(0xca), target);
    assert(near(share(target, "00"), total / 4) && near(share(target, "03"), total / 4));

    // A second address that reports power is left out: the shares belong to one outdoor unit
    target.last_custom_sensor_values.erase("00/65520");
    test_process_data(a5(0xc7), target);
    assert(target.last_custom_sensor_values.count("00/65520") == 0);
    test_process_data(a5(0xca), target);
    assert(near(share(target, "00"), total / 4));

    // A unit that fell silent for two minutes no longer takes part, and its share goes to zero
    // so that an energy sensor on top of it stops counting
    esphome::test_millis_value += 60000;
    for (uint8_t unit = 0; unit < 3; unit++)
        test_process_data(cmd20(unit, false), target);
    test_process_data(a5(0xca), target);
    esphome::test_millis_value += 61000;
    // The indoor timeout is independent of the next outdoor report.
    get_protocol("00")->protocol_update(&target);
    assert(share(target, "03") == 0.0f);
    for (uint8_t unit = 0; unit < 3; unit++)
        test_process_data(cmd20(unit, false), target);
    test_process_data(a5(0xca), target);
    assert(near(share(target, "00"), total / 3));
    assert(share(target, "03") == 0.0f);

    // The outdoor unit stops reporting its power: every share goes to zero
    esphome::test_millis_value += 60000;
    get_protocol("00")->protocol_update(&target);
    assert(near(share(target, "00"), total / 3)); // not yet
    esphome::test_millis_value += 61000;
    get_protocol("00")->protocol_update(&target);
    for (const char *unit : {"00", "01", "02", "03"})
        assert(share(target, unit) == 0.0f);

    // When it reports again the units that are still heard get their shares back
    for (uint8_t unit = 0; unit < 2; unit++)
        test_process_data(cmd20(unit, false), target);
    test_process_data(a5(0xca), target);
    assert(near(share(target, "00"), total / 2) && near(share(target, "01"), total / 2));
    assert(share(target, "02") == 0.0f);

    // Once the first outdoor power source has expired, a new source may take over.
    // Its own valve frame must be used, never a fresh frame from the previous source.
    non_nasa_power_split = NonNasaPowerSplit::Valve;
    esphome::test_millis_value += 121000;
    test_process_data(cmd20(0x00, true), target);
    test_process_data(cmd20(0x01, true), target);
    test_process_data(f1(0xca, 170, 260, 0, 0), target);
    test_process_data(f1(0xc7, 260, 170, 0, 0), target);
    test_process_data(a5(0xc7), target);
    assert(near(share(target, "00"), total * 2 / 3));
    assert(near(share(target, "01"), total / 3));
    non_nasa_power_split = NonNasaPowerSplit::Off;
}

// Unit c8 sends CmdF3 only: current and DC link voltage are published, the power is the
// current times the configured mains voltage (at 6.7 A all of it is real power)
static void test_f3_alone()
{
    cout << "test_f3_alone" << endl;
    DebugTarget target;
    reset(1000);
    test_process_data(f3(0xc8), target);
    assert(target.last_set_outdoor_current_address == "c8");
    assert(near(target.last_set_outdoor_current_value, 67.0f)); // raw: the sensor's default filter makes it 6.7 A
    assert(near(target.last_set_outdoor_voltage_value, 318.0f));
    assert(near(target.last_set_outdoor_instantaneous_power_value, 6.7f * 230.0f));
    assert(target.last_set_outdoor_cumulative_energy_value == 0.0f);

    esphome::test_millis_value = 1000 + 3600000;
    test_process_data(f3(0xc8), target);
    assert(fabs(target.last_set_outdoor_cumulative_energy_value - 6.7f * 230.0f) < 1.0f); // Wh after one hour

    // The mains voltage is configurable
    non_nasa_mains_voltage = 240.0f;
    test_process_data(f3(0xc8), target);
    assert(near(target.last_set_outdoor_instantaneous_power_value, 6.7f * 240.0f));
}

// Unit c9 sends CmdA5 too: its figure wins, CmdF3 keeps publishing current and voltage
static void test_a5_over_f3()
{
    cout << "test_a5_over_f3" << endl;
    DebugTarget target;
    reset(1000);
    test_process_data(a5(0xc9), target);
    assert(target.last_set_outdoor_instantaneous_power_address == "c9");
    assert(near(target.last_set_outdoor_instantaneous_power_value, 1609.0f));

    test_process_data(f3(0xc9), target);
    assert(near(target.last_set_outdoor_current_value, 67.0f));
    assert(near(target.last_set_outdoor_instantaneous_power_value, 1609.0f)); // not replaced by the estimate

    esphome::test_millis_value = 1000 + 1800000;
    test_process_data(a5(0xc9), target);
    assert(fabs(target.last_set_outdoor_cumulative_energy_value - 804.5f) < 1.0f); // 1609 W for half an hour
}

// Unit ca sends Cmd8D: nothing changes for it, CmdA5 and CmdF3 are ignored
static void test_8d_wins()
{
    cout << "test_8d_wins" << endl;
    DebugTarget target;
    reset(1000);
    test_process_data(cmd8d(0xca), target);
    assert(near(target.last_set_outdoor_current_value, 10.0f));
    assert(near(target.last_set_outdoor_instantaneous_power_value, 120.0f));

    test_process_data(a5(0xca), target);
    test_process_data(f3(0xca), target);
    assert(near(target.last_set_outdoor_current_value, 10.0f));
    assert(near(target.last_set_outdoor_voltage_value, 120.0f));
    assert(near(target.last_set_outdoor_instantaneous_power_value, 120.0f));
}

// Unit cb stops sending its source: after the timeout the next one takes over, and the energy
// keeps counting on the same counter, each interval once
static void test_fallback_after_timeout()
{
    cout << "test_fallback_after_timeout" << endl;
    DebugTarget target;
    reset(1000);
    test_process_data(cmd8d(0xcb), target); // 120 W
    esphome::test_millis_value = 1000 + 3600000;
    test_process_data(cmd8d(0xcb), target);
    assert(fabs(target.last_set_outdoor_cumulative_energy_value - 120.0f) < 0.5f); // 120 W for one hour

    // Cmd8D stops. Within the timeout the other messages change nothing ...
    const uint32_t last_8d = 1000 + 3600000;
    esphome::test_millis_value = last_8d + TIMEOUT_MS - 1;
    test_process_data(a5(0xcb), target);
    test_process_data(f3(0xcb), target);
    assert(near(target.last_set_outdoor_instantaneous_power_value, 120.0f));
    assert(near(target.last_set_outdoor_voltage_value, 120.0f));
    assert(fabs(target.last_set_outdoor_cumulative_energy_value - 120.0f) < 0.5f);

    // ... after it CmdA5 is the source. The counter goes on from 120 Wh: the three minutes since
    // the last Cmd8D are counted once, between its 120 W and the 1609 W of CmdA5
    esphome::test_millis_value = last_8d + TIMEOUT_MS;
    test_process_data(a5(0xcb), target);
    assert(near(target.last_set_outdoor_instantaneous_power_value, 1609.0f));
    const float after_switch = 120.0f + (120.0f + 1609.0f) / 2.0f * 0.05f; // trapezoid over 0.05 h
    assert(fabs(target.last_set_outdoor_cumulative_energy_value - after_switch) < 0.5f);
    // CmdF3 now publishes current and voltage, but not the power: no second count
    test_process_data(f3(0xcb), target);
    assert(near(target.last_set_outdoor_current_value, 67.0f));
    assert(near(target.last_set_outdoor_voltage_value, 318.0f));
    assert(near(target.last_set_outdoor_instantaneous_power_value, 1609.0f));
    assert(fabs(target.last_set_outdoor_cumulative_energy_value - after_switch) < 0.5f);

    // CmdA5 stops as well: CmdF3 takes over after the timeout
    const uint32_t last_a5 = last_8d + TIMEOUT_MS;
    esphome::test_millis_value = last_a5 + TIMEOUT_MS;
    test_process_data(f3(0xcb), target);
    assert(near(target.last_set_outdoor_instantaneous_power_value, 6.7f * 230.0f));
    const float after_second = after_switch + (1609.0f + 6.7f * 230.0f) / 2.0f * 0.05f;
    assert(fabs(target.last_set_outdoor_cumulative_energy_value - after_second) < 0.5f);

    // When Cmd8D returns it is the source again
    esphome::test_millis_value += 10000;
    test_process_data(cmd8d(0xcb), target);
    assert(near(target.last_set_outdoor_instantaneous_power_value, 120.0f));
    test_process_data(f3(0xcb), target);
    assert(near(target.last_set_outdoor_instantaneous_power_value, 120.0f));
}

// Unit cd is a single split whose Cmd8D holds the state of the indoor unit, not power, and keeps
// coming. Its CmdF3 has no voltage and it never sends CmdA5. With auto that Cmd8D is left out
// and CmdF3 is the source from its first message.
static void test_8d_without_power()
{
    cout << "test_8d_without_power" << endl;
    DebugTarget target;
    reset(1000);
    target.last_set_outdoor_voltage_address = "";
    // logged: heating (81), stopped (01), cooling (82), and 22, each with room and pipe temperature
    const vector<vector<uint8_t>> states = {
        {0x81, 0x00, 0x00, 0x00, 0xd3, 0x01, 0x0e, 0x00},
        {0x01, 0x00, 0x00, 0x00, 0xee, 0x01, 0x70, 0x00},
        {0x82, 0x04, 0x00, 0x00, 0xf4, 0x00, 0xf0, 0x00},
        {0x22, 0x00, 0x00, 0x00, 0xd8, 0x00, 0xd2, 0x00},
        // Synthetic fan-only state, off and on (#458; a real fan capture is still needed).
        {0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
        {0x88, 0x04, 0x00, 0x00, 0xd8, 0x00, 0xd2, 0x00},
    };
    for (const auto &state : states)
    {
        test_process_data(frame(0xcd, 0xf0, 0x8d, state), target);
        assert(target.last_set_outdoor_instantaneous_power_address != "cd");
        assert(target.last_set_outdoor_current_address != "cd");
        assert(target.last_set_outdoor_voltage_address != "cd");
    }
    // logged at 76 Hz: 4.1 A
    test_process_data(frame(0xcd, 0x00, 0xf3, {0x4c, 0x1e, 0x02, 0x41, 0x29, 0x00, 0x00, 0x00}), target);
    assert(target.last_set_outdoor_instantaneous_power_address == "cd");
    assert(near(target.last_set_outdoor_instantaneous_power_value, 4.1f * 230.0f));
    assert(near(target.last_set_outdoor_current_value, 41.0f));

    // The same message keeps coming and changes nothing
    test_process_data(frame(0xcd, 0xf0, 0x8d, states[0]), target);
    assert(near(target.last_set_outdoor_instantaneous_power_value, 4.1f * 230.0f));

    // non_nasa_power_source: cmd8d still takes every Cmd8D as power
    non_nasa_power_source = NonNasaPowerSource::Cmd8D;
    test_process_data(frame(0xcd, 0xf0, 0x8d, states[0]), target);
    assert(near(target.last_set_outdoor_current_value, 21.1f)); // byte 8 (d3) read as current
}

// Up to 2.2 A the units measured do not correct their power factor: 0.72 of current times
// voltage is real power there, all of it from 2.8 A, a straight line between
static void test_f3_low_load()
{
    cout << "test_f3_low_load" << endl;
    DebugTarget target;
    reset(1000);
    // logged at 47 Hz, where the unit stayed for eleven hours: 2.2 A
    test_process_data(frame(0xce, 0x00, 0xf3, {0x4e, 0x1e, 0x02, 0x30, 0x16, 0x00, 0x00, 0x00}), target);
    assert(near(target.last_set_outdoor_current_value, 22.0f));
    assert(near(target.last_set_outdoor_instantaneous_power_value, 2.2f * 230.0f * 0.72f));
    // 2.5 A is half way up the line (0.86), 2.8 A and 3.0 A are at the full product
    test_process_data(frame(0xce, 0x00, 0xf3, {0x4e, 0x1e, 0x02, 0x30, 25, 0x00, 0x00, 0x00}), target);
    assert(fabs(target.last_set_outdoor_instantaneous_power_value - 2.5f * 230.0f * 0.86f) < 0.05f);
    test_process_data(frame(0xce, 0x00, 0xf3, {0x4e, 0x1e, 0x02, 0x30, 28, 0x00, 0x00, 0x00}), target);
    assert(near(target.last_set_outdoor_instantaneous_power_value, 2.8f * 230.0f));
    test_process_data(frame(0xce, 0x00, 0xf3, {0x4e, 0x1e, 0x02, 0x30, 30, 0x00, 0x00, 0x00}), target);
    assert(near(target.last_set_outdoor_instantaneous_power_value, 3.0f * 230.0f));
    // stopped: 0 A, 0 W
    test_process_data(frame(0xce, 0x00, 0xf3, {0x64, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00}), target);
    assert(near(target.last_set_outdoor_instantaneous_power_value, 0.0f));
}

// Unit cc is the same kind of single split with the source named in the configuration:
// non_nasa_power_source: cmdf3 makes CmdF3 the source and leaves Cmd8D alone.
static void test_forced_f3()
{
    cout << "test_forced_f3" << endl;
    DebugTarget target;
    reset(1000);
    non_nasa_power_source = NonNasaPowerSource::CmdF3;
    non_nasa_mains_voltage = 233.0f;
    target.last_set_outdoor_voltage_address = "";
    // logged at 76 Hz: Cmd8D with room and pipe temperature bytes, CmdF3 with 4.1 A and voltage 0
    test_process_data(frame(0xcc, 0x00, 0x8d, {0x81, 0x00, 0x00, 0x01, 0x01, 0x01, 0x77, 0x00}), target);
    assert(target.last_set_outdoor_instantaneous_power_address != "cc");
    assert(target.last_set_outdoor_current_address != "cc");
    test_process_data(frame(0xcc, 0x00, 0xf3, {0x4c, 0x1e, 0x02, 0x41, 0x29, 0x00, 0x00, 0x00}), target);
    assert(target.last_set_outdoor_instantaneous_power_address == "cc");
    assert(near(target.last_set_outdoor_instantaneous_power_value, 4.1f * 233.0f));
    assert(near(target.last_set_outdoor_current_value, 41.0f));
    assert(target.last_set_outdoor_voltage_address != "cc"); // voltage 0 is not published

    // The forced source also holds when another message would win in auto mode
    test_process_data(a5(0xcc), target);
    assert(near(target.last_set_outdoor_instantaneous_power_value, 4.1f * 233.0f));
    non_nasa_power_source = NonNasaPowerSource::CmdA5;
    test_process_data(a5(0xcc), target);
    assert(near(target.last_set_outdoor_instantaneous_power_value, 1609.0f));
}

// logged on a single split (indoor AR12RXWXCWKNEU): the unit's own energy counter in byte 6,
// here 0.8 kWh since it was switched on. The multi split sends this message all zero.
static string c5(uint8_t src, uint8_t steps) { return frame(src, 0x00, 0xc5, {0x00, 0x00, steps, 0x00, 0x00, 0x00, 0x00, 0x00}); }

static bool near_wh(float a, float b) { return fabs(a - b) < 0.5f; }

// One CmdF3 a minute at 6.7 A: 1541 W, 25.68 Wh a minute. With steps the unit also repeats its
// energy counter each minute (a real unit sends it every 12 s).
static void minutes_of_f3(DebugTarget &target, uint8_t src, int minutes, int steps = -1)
{
    for (int i = 0; i < minutes; i++)
    {
        esphome::test_millis_value += 60000;
        if (steps >= 0)
            test_process_data(c5(src, (uint8_t)steps), target);
        test_process_data(f3(src), target);
    }
}

// A unit that counts its own energy: the published energy is set to the counter at each step and
// the integrated power only fills in between two steps
static void test_energy_counter()
{
    cout << "test_energy_counter" << endl;
    DebugTarget target;
    reset(5000000);
    non_nasa_energy_counter = true;
    const float per_minute = 6.7f * 230.0f / 60.0f;

    test_process_data(f3(0xd1), target);
    test_process_data(c5(0xd1, 8), target);
    // Until the counter has been seen to rise the integrated power counts alone
    minutes_of_f3(target, 0xd1, 2, 8);
    assert(near_wh(target.last_set_outdoor_cumulative_energy_value, 2 * per_minute));

    // The first step seen: how far the counter was into it is not known, nothing is added
    test_process_data(c5(0xd1, 9), target);
    assert(near_wh(target.last_set_outdoor_cumulative_energy_value, 2 * per_minute));

    // Five minutes integrate to 128 Wh, but the counter has not stepped: no more than one step
    minutes_of_f3(target, 0xd1, 5, 9);
    assert(near_wh(target.last_set_outdoor_cumulative_energy_value, 2 * per_minute + 100.0f));
    test_process_data(c5(0xd1, 10), target);
    assert(near_wh(target.last_set_outdoor_cumulative_energy_value, 2 * per_minute + 100.0f));

    // The next step comes after one minute (25.68 Wh integrated): set to the counter
    minutes_of_f3(target, 0xd1, 1, 10);
    assert(near_wh(target.last_set_outdoor_cumulative_energy_value, 3 * per_minute + 100.0f));
    test_process_data(c5(0xd1, 11), target);
    assert(target.last_set_outdoor_cumulative_energy_address == "d1");
    assert(near_wh(target.last_set_outdoor_cumulative_energy_value, 2 * per_minute + 200.0f));

    // Switched off: the counter is back at 0, which is not counted
    test_process_data(c5(0xd1, 0), target);
    assert(near_wh(target.last_set_outdoor_cumulative_energy_value, 2 * per_minute + 200.0f));
    minutes_of_f3(target, 0xd1, 1, 0);
    assert(near_wh(target.last_set_outdoor_cumulative_energy_value, 3 * per_minute + 200.0f));

    // CmdC5 stops for longer than the timeout: the integrated power counts alone again
    minutes_of_f3(target, 0xd1, 10);
    assert(near_wh(target.last_set_outdoor_cumulative_energy_value, 13 * per_minute + 200.0f));

    // CmdC5 comes back: the first step seen only marks the start, nothing is counted twice
    minutes_of_f3(target, 0xd1, 1, 3);
    assert(near_wh(target.last_set_outdoor_cumulative_energy_value, 14 * per_minute + 200.0f));
    test_process_data(c5(0xd1, 4), target);
    assert(near_wh(target.last_set_outdoor_cumulative_energy_value, 14 * per_minute + 200.0f));
    // ... and from there the counter leads again: a step after one minute is a whole 100 Wh
    minutes_of_f3(target, 0xd1, 1, 4);
    test_process_data(c5(0xd1, 5), target);
    assert(near_wh(target.last_set_outdoor_cumulative_energy_value, 14 * per_minute + 300.0f));
}

// The counter is one byte: after 255 it goes on from 0, which is a step like any other. A fall
// from any other value is the unit being switched off and counts nothing.
static void test_energy_counter_rollover()
{
    cout << "test_energy_counter_rollover" << endl;
    DebugTarget target;
    reset(7000000);
    non_nasa_energy_counter = true;
    const float per_minute = 6.7f * 230.0f / 60.0f;

    test_process_data(f3(0xd4), target);
    test_process_data(c5(0xd4, 253), target);
    test_process_data(c5(0xd4, 254), target); // first step seen
    minutes_of_f3(target, 0xd4, 1, 254);
    test_process_data(c5(0xd4, 255), target);
    assert(near_wh(target.last_set_outdoor_cumulative_energy_value, 100.0f));
    minutes_of_f3(target, 0xd4, 1, 255);
    assert(near_wh(target.last_set_outdoor_cumulative_energy_value, 100.0f + per_minute));
    test_process_data(c5(0xd4, 0), target);
    assert(near_wh(target.last_set_outdoor_cumulative_energy_value, 200.0f));
    minutes_of_f3(target, 0xd4, 1, 0);
    test_process_data(c5(0xd4, 1), target);
    assert(near_wh(target.last_set_outdoor_cumulative_energy_value, 300.0f));

    // An ESP restart is a fresh start: energy from 0, and the counter standing at 45 adds nothing
    test_process_data(f3(0xd5), target);
    test_process_data(c5(0xd5, 45), target);
    assert(near_wh(target.last_set_outdoor_cumulative_energy_value, 0.0f));
    minutes_of_f3(target, 0xd5, 1, 45);
    assert(near_wh(target.last_set_outdoor_cumulative_energy_value, per_minute));
    non_nasa_energy_counter = false;
}

// A unit whose CmdC5 stays zero (multi split) and a unit with the option off keep the integrated power
static void test_energy_counter_not_used()
{
    cout << "test_energy_counter_not_used" << endl;
    DebugTarget target;
    reset(9000000);
    non_nasa_energy_counter = true;
    const float per_minute = 6.7f * 230.0f / 60.0f;

    test_process_data(f3(0xd2), target);
    for (int i = 0; i < 10; i++)
    {
        minutes_of_f3(target, 0xd2, 1, 0);
    }
    assert(near_wh(target.last_set_outdoor_cumulative_energy_value, 10 * per_minute));

    non_nasa_energy_counter = false;
    test_process_data(f3(0xd3), target);
    test_process_data(c5(0xd3, 1), target);
    test_process_data(c5(0xd3, 2), target);
    minutes_of_f3(target, 0xd3, 10);
    test_process_data(c5(0xd3, 3), target);
    assert(near_wh(target.last_set_outdoor_cumulative_energy_value, 10 * per_minute));
}

// non_nasa_mains_voltage: auto takes the mains voltage from the DC link voltage
static void test_mains_voltage_from_dc_link()
{
    cout << "test_mains_voltage_from_dc_link" << endl;
    DebugTarget target;
    reset(1000);
    non_nasa_mains_voltage_auto = true;

    // Multi split d6: 6.7 A, DC link 318 V in CmdF3. Running, so the mains is 318 / 1.30 = 244.6 V
    test_process_data(f3(0xd6), target);
    assert(near(target.last_custom_sensor_values["d6/62448"], 318.0f / 1.30f)); // 0xF3F0
    assert(near(target.last_set_outdoor_instantaneous_power_value, 6.7f * 318.0f / 1.30f));

    // Single split d7: no voltage in CmdF3 (logged frame, 2.2 A), so the configured 230 V counts ...
    const string f3_single = frame(0xd7, 0x00, 0xf3, {0x4e, 0x1e, 0x02, 0x30, 0x16, 0x00, 0x00, 0x00});
    test_process_data(f3_single, target);
    assert(target.last_custom_sensor_values.count("d7/62448") == 0);
    assert(near(target.last_set_outdoor_instantaneous_power_value, 2.2f * 230.0f * 0.72f));
    // ... until CmdF4 brings the DC link: 0xa2 = 324 V, 249.2 V mains while running
    test_process_data(frame(0xd7, 0x00, 0xf4, {0x3d, 0x00, 0xa2, 0, 0, 0, 0, 0}), target);
    test_process_data(f3_single, target);
    assert(near(target.last_custom_sensor_values["d7/62448"], 324.0f / 1.30f));
    assert(near(target.last_set_outdoor_instantaneous_power_value, 2.2f * 324.0f / 1.30f * 0.72f));

    // A reading far from the last one moves the estimate slowly: after 30 s a tenth of the way
    esphome::test_millis_value += 30000;
    test_process_data(frame(0xd7, 0x00, 0xf4, {0x3d, 0x00, 0xac, 0, 0, 0, 0, 0}), target); // 344 V
    test_process_data(f3_single, target);
    const float expected = 324.0f / 1.30f + (344.0f - 324.0f) / 1.30f * 0.1f;
    assert(near(target.last_custom_sensor_values["d7/62448"], expected));

    // An inverter that is switched off in standby reads a few volts (12 V logged on an
    // RC071DHXEA): no mains voltage, the estimate stays
    test_process_data(frame(0xd7, 0x00, 0xf4, {0x37, 0x00, 0x06, 0, 0, 0, 0, 0}), target);
    test_process_data(f3_single, target);
    assert(near(target.last_custom_sensor_values["d7/62448"], expected));

    // Without the option the configured voltage counts, whatever the DC link says
    non_nasa_mains_voltage_auto = false;
    test_process_data(f3_single, target);
    assert(near(target.last_set_outdoor_instantaneous_power_value, 2.2f * 230.0f * 0.72f));
}

static void test_mains_estimate_expiry_and_bounds()
{
    DebugTarget target;
    reset(1000);
    non_nasa_mains_voltage_auto = true;
    const auto invalid = frame(0xd8, 0x00, 0xf3, {0x4e, 0x1e, 0x02, 0x30, 0x16, 0x00, 0, 0});
    const auto good = frame(0xd8, 0x00, 0xf3, {0x4e, 0x1e, 0x02, 0x30, 0x16, 0xa2, 0, 0});
    const auto too_high = frame(0xd8, 0x00, 0xf3, {0x4e, 0x1e, 0x02, 0x30, 0x16, 0xd2, 0, 0});
    const auto too_low = frame(0xd8, 0x00, 0xf3, {0x4e, 0x1e, 0x02, 0x30, 0x16, 0x64, 0, 0});
    test_process_data(good, target);
    assert(near(target.last_custom_sensor_values["d8/62448"], 324.0f / 1.30f));
    esphome::test_millis_value += 150000;
    test_process_data(too_high, target); // 420 V DC / 1.30 exceeds 280 V AC
    assert(near(target.last_custom_sensor_values["d8/62448"], 324.0f / 1.30f));
    esphome::test_millis_value += 149999;
    test_process_data(too_low, target); // 200 V DC / 1.30 is below 180 V AC
    assert(near(target.last_custom_sensor_values["d8/62448"], 324.0f / 1.30f));
    esphome::test_millis_value++;
    test_process_data(invalid, target);
    assert(std::isnan(target.last_custom_sensor_values["d8/62448"]));
    assert(near(target.last_set_outdoor_instantaneous_power_value, 2.2f * 230.0f * 0.72f));
    // The next valid value starts a new estimate, without averaging in stale data.
    const auto restored = frame(0xd8, 0x00, 0xf3, {0x4e, 0x1e, 0x02, 0x30, 0x16, 0x96, 0, 0});
    test_process_data(restored, target);
    assert(near(target.last_custom_sensor_values["d8/62448"], 300.0f / 1.30f));
    // A different outdoor source must fall back, not borrow d8's reading.
    test_process_data(frame(0xd9, 0x00, 0xf3, {0x4e, 0x1e, 0x02, 0x30, 0x16, 0, 0, 0}), target);
    assert(target.last_custom_sensor_values.count("d9/62448") == 0);
    assert(near(target.last_set_outdoor_instantaneous_power_value, 2.2f * 230.0f * 0.72f));
    // Stale F3 current must not qualify a later F4 reading.
    esphome::test_millis_value += 300000;
    test_process_data(frame(0xd9, 0x00, 0xf4, {0x3d, 0, 0xa2, 0, 0, 0, 0, 0}), target);
    test_process_data(frame(0xd9, 0x00, 0xf3, {0x4e, 0x1e, 0x02, 0x30, 0x16, 0, 0, 0}), target);
    assert(target.last_custom_sensor_values.count("d9/62448") == 0);
    // Fresh readings remain fresh across millis wraparound.
    esphome::test_millis_value = UINT32_MAX - 1000;
    test_process_data(frame(0xda, 0x00, 0xf3, {0x4e, 0x1e, 0x02, 0x30, 0x16, 0xa2, 0, 0}), target);
    esphome::test_millis_value += 2000;
    test_process_data(frame(0xda, 0x00, 0xf3, {0x4e, 0x1e, 0x02, 0x30, 0x16, 0, 0, 0}), target);
    assert(near(target.last_custom_sensor_values["da/62448"], 324.0f / 1.30f));
}

static bool suggested(const string &part)
{
    for (const auto &suggestion : non_nasa_suggestions())
    {
        if (suggestion.find(part) != string::npos)
            return true;
    }
    return false;
}

// Options that are off are suggested once the bus shows what they need
static void test_suggestions()
{
    cout << "test_suggestions" << endl;
    DebugTarget target;
    reset(1000);
    non_nasa_energy_counter = false;
    non_nasa_mains_voltage_auto = false;
    non_nasa_power_split = NonNasaPowerSplit::Off;

    // Outdoor unit dc estimates its power from CmdF3 and its DC link reads 318 V
    assert(!suggested("Outdoor unit dc"));
    test_process_data(f3(0xdc), target);
    assert(suggested("Outdoor unit dc: estimated mains voltage from DC link is about 245 V, the power estimate uses 230 V"));
    non_nasa_mains_voltage_auto = true;
    assert(!suggested("Outdoor unit dc: estimated mains voltage"));
    non_nasa_mains_voltage_auto = false;
    // A unit that reports its own power (CmdA5) has no use for the mains voltage
    test_process_data(f3(0xdd), target);
    assert(suggested("Outdoor unit dd: estimated mains voltage"));
    test_process_data(a5(0xdd), target);
    assert(!suggested("Outdoor unit dd: estimated mains voltage"));

    // Explicit source choice takes priority over the history of received sources.
    non_nasa_power_source = NonNasaPowerSource::CmdA5;
    assert(!suggested("Outdoor unit dc: estimated mains voltage"));
    non_nasa_power_source = NonNasaPowerSource::Cmd8D;
    assert(!suggested("Outdoor unit dc: estimated mains voltage"));
    non_nasa_power_source = NonNasaPowerSource::CmdF3;
    assert(suggested("Outdoor unit dd: estimated mains voltage"));
    non_nasa_power_source = NonNasaPowerSource::Auto;
    // When A5 (or 8D) stops reporting, F3 becomes the active source again.
    test_process_data(cmd8d(0xdd), target);
    assert(!suggested("Outdoor unit dd: estimated mains voltage"));
    esphome::test_millis_value += TIMEOUT_MS;
    test_process_data(f3(0xdd), target);
    assert(suggested("Outdoor unit dd: estimated mains voltage"));
    assert(!suggested("Outdoor unit dc: estimated mains voltage")); // F3 itself is stale
    // Refresh F3 current without a voltage: an old estimate must expire after five minutes.
    const auto no_voltage = frame(0xdd, 0x00, 0xf3, {0x4e, 0x1e, 0x02, 0x30, 0x16, 0, 0, 0});
    const auto f4 = frame(0xdd, 0x00, 0xf4, {0x3d, 0, 0xa2, 0, 0, 0, 0, 0});
    esphome::test_millis_value += 299999;
    test_process_data(no_voltage, target);
    assert(suggested("Outdoor unit dd: estimated mains voltage"));
    esphome::test_millis_value++;
    assert(!suggested("Outdoor unit dd: estimated mains voltage"));
    // A fresh F4 can restore the hint, but never using stale F3 compressor state.
    test_process_data(f4, target);
    assert(suggested("Outdoor unit dd: estimated mains voltage"));
    // The suggestion is read-only: fixed-voltage power is still used, and no auto sensor is exposed.
    assert(near(target.last_set_outdoor_instantaneous_power_value, 2.2f * 230.0f * 0.72f));
    assert(target.last_custom_sensor_values.count("dd/62448") == 0);
    esphome::test_millis_value += 300000;
    test_process_data(f4, target);
    test_process_data(no_voltage, target);
    assert(!suggested("Outdoor unit dd: estimated mains voltage"));
    // Implausible readings do not renew the hint.
    test_process_data(frame(0xdd, 0x00, 0xf3, {0x4e, 0x1e, 0x02, 0x30, 0x16, 0xd2, 0, 0}), target);
    assert(!suggested("Outdoor unit dd: estimated mains voltage"));
    // Wraparound must not invalidate a fresh reading.
    esphome::test_millis_value = UINT32_MAX - 1000;
    test_process_data(f3(0xdf), target);
    esphome::test_millis_value += 2000;
    assert(suggested("Outdoor unit df: estimated mains voltage"));
    esphome::test_millis_value += 300000;
    assert(!suggested("Outdoor unit df: estimated mains voltage"));

    // A counter that goes up is suggested, one that stands still is not
    test_process_data(frame(0xdc, 0x00, 0xc5, {0x00, 0x00, 0x05, 0, 0, 0, 0, 0}), target);
    assert(!suggested("Outdoor unit dc counts its own energy"));
    test_process_data(frame(0xdc, 0x00, 0xc5, {0x00, 0x00, 0x06, 0, 0, 0, 0, 0}), target);
    assert(suggested("Outdoor unit dc counts its own energy"));
    non_nasa_energy_counter = true;
    assert(!suggested("counts its own energy"));
    non_nasa_energy_counter = false;

    // Two indoor units that ask for capacity make a multi split
    test_process_data(frame(0x30, 0xdc, 0x40, {0, 0, 0, 0, 0, 0x1b, 0, 0x07}), target);
    test_process_data(frame(0x31, 0xdc, 0x40, {0, 0, 0, 0, 0, 0x1b, 0, 0x07}), target);
    assert(suggested("indoor units share one outdoor unit"));
    non_nasa_power_split = NonNasaPowerSplit::Capacity;
    assert(!suggested("indoor units share one outdoor unit"));
    non_nasa_power_split = NonNasaPowerSplit::Off;
}

int main()
{
    test_suggestions();
    test_power_split();
    test_f3_alone();
    test_a5_over_f3();
    test_8d_wins();
    test_fallback_after_timeout();
    test_8d_without_power();
    test_f3_low_load();
    test_forced_f3();
    test_energy_counter();
    test_energy_counter_rollover();
    test_energy_counter_not_used();
    test_mains_voltage_from_dc_link();
    test_mains_estimate_expiry_and_bounds();
    cout << "all Non-NASA power tests passed" << endl;
}
