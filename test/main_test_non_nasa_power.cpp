// Regression tests for the power of Non-NASA outdoor units: Cmd8D where the unit sends it,
// otherwise CmdA5 (the unit's own figure in W) and CmdF3 (inverter current and voltage).
// Frames marked "logged" come from an AJ080RCJ4EG multi-split, which never sends Cmd8D.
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

// Unit c8 sends CmdF3 only: current, voltage and their product are published
static void test_f3_alone()
{
    cout << "test_f3_alone" << endl;
    DebugTarget target;
    esphome::test_millis_value = 1000;
    // logged: 41 Hz, capacity 3.2 kW, 6.7 A, 318 V
    test_process_data(frame(0xc8, 0x01, 0xf3, {0x26, 0x12, 0x04, 0x80, 0x43, 0x9f, 0x4a, 0x00}), target);
    assert(target.last_set_outdoor_current_address == "c8");
    assert(near(target.last_set_outdoor_current_value, 67.0f)); // raw: the sensor's default filter makes it 6.7 A
    assert(near(target.last_set_outdoor_voltage_value, 318.0f));
    assert(near(target.last_set_outdoor_instantaneous_power_value, 6.7f * 318.0f));
    assert(target.last_set_outdoor_cumulative_energy_value == 0.0f);

    esphome::test_millis_value = 1000 + 3600000;
    test_process_data(frame(0xc8, 0x01, 0xf3, {0x26, 0x12, 0x04, 0x80, 0x43, 0x9f, 0x4a, 0x00}), target);
    assert(fabs(target.last_set_outdoor_cumulative_energy_value - 6.7f * 318.0f) < 1.0f); // Wh after one hour
}

// Unit c9 sends CmdA5 too: its figure wins, CmdF3 keeps publishing current and voltage
static void test_a5_over_f3()
{
    cout << "test_a5_over_f3" << endl;
    DebugTarget target;
    esphome::test_millis_value = 1000;
    // logged: 1609 W
    test_process_data(frame(0xc9, 0x00, 0xa5, {0xff, 0xff, 0xff, 0xff, 0x06, 0x49, 0x00, 0x00}), target);
    assert(target.last_set_outdoor_instantaneous_power_address == "c9");
    assert(near(target.last_set_outdoor_instantaneous_power_value, 1609.0f));

    test_process_data(frame(0xc9, 0x01, 0xf3, {0x26, 0x12, 0x04, 0x80, 0x43, 0x9f, 0x4a, 0x00}), target);
    assert(near(target.last_set_outdoor_current_value, 67.0f));
    assert(near(target.last_set_outdoor_instantaneous_power_value, 1609.0f)); // not replaced by 6.7 A x 318 V

    esphome::test_millis_value = 1000 + 1800000;
    test_process_data(frame(0xc9, 0x00, 0xa5, {0xff, 0xff, 0xff, 0xff, 0x06, 0x49, 0x00, 0x00}), target);
    assert(fabs(target.last_set_outdoor_cumulative_energy_value - 804.5f) < 1.0f); // 1609 W for half an hour
}

// Unit ca sends Cmd8D: nothing changes for it, CmdA5 and CmdF3 are ignored
static void test_8d_wins()
{
    cout << "test_8d_wins" << endl;
    DebugTarget target;
    esphome::test_millis_value = 1000;
    test_process_data(frame(0xca, 0x00, 0x8d, {0, 0, 0, 0, 100, 0, 60, 0}), target);
    assert(near(target.last_set_outdoor_current_value, 10.0f));
    assert(near(target.last_set_outdoor_instantaneous_power_value, 120.0f));

    test_process_data(frame(0xca, 0x00, 0xa5, {0xff, 0xff, 0xff, 0xff, 0x06, 0x49, 0x00, 0x00}), target);
    test_process_data(frame(0xca, 0x01, 0xf3, {0x26, 0x12, 0x04, 0x80, 0x43, 0x9f, 0x4a, 0x00}), target);
    assert(near(target.last_set_outdoor_current_value, 10.0f));
    assert(near(target.last_set_outdoor_voltage_value, 120.0f));
    assert(near(target.last_set_outdoor_instantaneous_power_value, 120.0f));
}

int main()
{
    test_f3_alone();
    test_a5_over_f3();
    test_8d_wins();
    cout << "all Non-NASA power tests passed" << endl;
}
