// Regression tests for the power of Non-NASA outdoor units: Cmd8D where the unit sends it,
// otherwise CmdA5 (the unit's own figure in W) and CmdF3 (an estimate from the inverter current).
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
    esphome::test_millis_value = now;
}

// Unit c8 sends CmdF3 only: current and DC link voltage are published, the power is the
// current times the configured mains voltage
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

// Unit cc is a single split whose Cmd8D holds the state of the indoor unit, not power, and keeps
// coming, so a timeout never helps. Its CmdF3 has no voltage and it never sends CmdA5.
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

int main()
{
    test_f3_alone();
    test_a5_over_f3();
    test_8d_wins();
    test_fallback_after_timeout();
    test_forced_f3();
    cout << "all Non-NASA power tests passed" << endl;
}
