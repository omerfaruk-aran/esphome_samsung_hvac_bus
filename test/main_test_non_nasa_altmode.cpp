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

static void expect_altmode(DebugTarget &target, const string &hex, int expected)
{
    target.last_set_altmode_address = "";
    feed(target, hex);
    assert(target.last_set_altmode_address == "01");
    assert((int)target.last_set_altmode_value == expected);
}

int main(int argc, char *argv[])
{
    DebugTarget target;

    // Before any Cmd23 a Cmd20 reports no alt mode
    expect_altmode(target, cmd20(), 0);

    expect_altmode(target, CMD23_WINDFREE, 9);
    // Cmd20 comes more often than Cmd23 and must not reset what Cmd23 reported
    expect_altmode(target, cmd20(), 9);

    expect_altmode(target, CMD23_QUIET, 2);
    expect_altmode(target, cmd20(), 2);

    expect_altmode(target, CMD23_FAST, 3);
    expect_altmode(target, cmd20(), 3);

    expect_altmode(target, CMD23_NONE, 0);
    expect_altmode(target, cmd20(), 0);

    cout << "all Non-NASA alt mode tests passed" << endl;
}
