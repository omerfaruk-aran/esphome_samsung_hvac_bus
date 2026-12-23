// Tests for the alt mode (preset) that Non-NASA indoor units report in Cmd23.
// The Cmd23 and Cmd20 frames are logged ones from AR09RXWXCWKNEU indoor units on an AJ080RCJ4EG.
#include "test_stuff.h"
#include "../components/samsung_ac/protocol_non_nasa.h"

using namespace std;
using namespace esphome::samsung_ac;

static const string CMD23_NONE = "3201c8230000005500000003bc34";
static const string CMD23_WINDFREE = "3201c8231000005500000003ac34";
static const string CMD23_QUIET = "3201c8232000003200000003fb34";
static const string CMD23_FAST = "3201c8230300005500000003bf34";

static uint8_t checksum(const vector<uint8_t> &data)
{
    uint8_t crc = data[1];
    for (int i = 2; i < 12; i++)
        crc ^= data[i];
    return crc;
}

// Cmd20 status of indoor unit 01: heating, on, 22 degrees
static string cmd20()
{
    vector<uint8_t> data{0x32, 0x01, 0xc8, 0x20, 22 + 55, 23 + 55, 0x50, 0x1a, 0x84, 0, 0, 0x50, 0, 0x34};
    data[12] = checksum(data);
    return bytes_to_hex(data);
}

static void feed(DebugTarget &target, const string &hex)
{
    auto bytes = hex_to_bytes(hex);
    assert(process_data(bytes, &target).type == DecodeResultType::Processed);
}

static void expect_preset(DebugTarget &target, const string &hex, ReportedPreset expected)
{
    target.last_set_reported_preset_address = "";
    target.last_set_altmode_address = "";
    feed(target, hex);
    assert(target.last_set_reported_preset_address == "01");
    assert(target.last_set_reported_preset_value == expected);
    // The preset is reported by name; the value comes from the configuration of the device
    assert(target.last_set_altmode_address == "");
}

int main(int argc, char *argv[])
{
    DebugTarget target;
    esphome::test_millis_value = 1000;

    // Before any Cmd23 a Cmd20 reports no preset
    expect_preset(target, cmd20(), ReportedPreset::None);

    expect_preset(target, CMD23_WINDFREE, ReportedPreset::WindFree);
    // Cmd20 comes more often than Cmd23 and must not reset what Cmd23 reported
    expect_preset(target, cmd20(), ReportedPreset::WindFree);

    expect_preset(target, CMD23_QUIET, ReportedPreset::Quiet);
    expect_preset(target, cmd20(), ReportedPreset::Quiet);

    expect_preset(target, CMD23_FAST, ReportedPreset::Fast);
    expect_preset(target, cmd20(), ReportedPreset::Fast);

    expect_preset(target, CMD23_NONE, ReportedPreset::None);
    expect_preset(target, cmd20(), ReportedPreset::None);

    // Stale data: when Cmd23 stops coming, its last report counts for 60 s ...
    esphome::test_millis_value = 100000;
    expect_preset(target, CMD23_WINDFREE, ReportedPreset::WindFree);
    esphome::test_millis_value = 100000 + 59999;
    expect_preset(target, cmd20(), ReportedPreset::WindFree);
    // ... and after that Cmd20 reports no preset
    esphome::test_millis_value = 100000 + 60000;
    expect_preset(target, cmd20(), ReportedPreset::None);
    // A new Cmd23 counts again
    expect_preset(target, CMD23_QUIET, ReportedPreset::Quiet);
    expect_preset(target, cmd20(), ReportedPreset::Quiet);

    // The timeout also holds across the wraparound of millis()
    esphome::test_millis_value = 0xFFFFFF00;
    expect_preset(target, CMD23_FAST, ReportedPreset::Fast);
    esphome::test_millis_value = 0x00000100; // 512 ms later
    expect_preset(target, cmd20(), ReportedPreset::Fast);

    cout << "all Non-NASA alt mode tests passed" << endl;
}
