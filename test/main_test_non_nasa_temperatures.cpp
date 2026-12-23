// Tests for the 0.1 degree temperatures that Non-NASA indoor units report in Cmd2F.
// The frames are logged ones from AR09RXWXCWKNEU indoor units on an AJ080RCJ4EG.
#include <cmath>
#include "test_stuff.h"
#include "../components/samsung_ac/protocol_non_nasa.h"

using namespace std;
using namespace esphome::samsung_ac;

// Indoor unit 01: target 16, room 24, pipe in 27, pipe out 26 (whole degrees)
static const string CMD20_UNIT_01 = "3201c820474f52f8820000519834";
// Indoor unit 01: room 24.0, pipe in 34.1, pipe out 33.7
static const string CMD2F_UNIT_01 = "3201c82f00a000f001550151b234";
// Indoor unit 00, which sends no Cmd2F in this test
static const string CMD20_UNIT_00 = "3200c8204b5059000110005ae134";

static void feed(DebugTarget &target, const string &hex)
{
    auto bytes = hex_to_bytes(hex);
    assert(process_data(bytes, &target).type == DecodeResultType::Processed);
}

static bool near(float a, float b)
{
    return fabs(a - b) < 0.01f;
}

int main(int argc, char *argv[])
{
    DebugTarget target;

    // Without Cmd2F the temperatures come from Cmd20
    feed(target, CMD20_UNIT_01);
    assert(target.last_set_room_temperature_address == "01");
    assert(near(target.last_set_room_temperature_value, 24));
    assert(near(target.last_set_indoor_eva_in_temperature_value, 27));
    assert(near(target.last_set_indoor_eva_out_temperature_value, 26));

    feed(target, CMD2F_UNIT_01);
    assert(target.last_set_room_temperature_address == "01");
    assert(near(target.last_set_room_temperature_value, 24.0f));
    assert(target.last_set_indoor_eva_in_temperature_address == "01");
    assert(near(target.last_set_indoor_eva_in_temperature_value, 34.1f));
    assert(near(target.last_set_indoor_eva_out_temperature_value, 33.7f));

    // From now on Cmd20 of this unit must not overwrite them with whole degrees
    target.last_set_room_temperature_address = "";
    target.last_set_indoor_eva_in_temperature_address = "";
    feed(target, CMD20_UNIT_01);
    assert(target.last_set_room_temperature_address == "");
    assert(target.last_set_indoor_eva_in_temperature_address == "");
    // ... but the target temperature still comes from Cmd20
    assert(target.last_set_target_temperature_address == "01");
    assert(near(target.last_set_target_temperature_value, 16));

    // A unit that has not sent Cmd2F keeps using Cmd20
    feed(target, CMD20_UNIT_00);
    assert(target.last_set_room_temperature_address == "00");
    assert(near(target.last_set_room_temperature_value, 25));
    assert(target.last_set_indoor_eva_in_temperature_address == "00");

    // Negative values: 16 bit two's complement, -1.5 degrees
    vector<uint8_t> cold{0x32, 0x01, 0xc8, 0x2f, 0x00, 0xa0, 0xff, 0xf1, 0xff, 0xf1, 0xff, 0xf1, 0, 0x34};
    for (int i = 1; i < 12; i++)
        cold[12] ^= cold[i];
    feed(target, bytes_to_hex(cold));
    assert(near(target.last_set_room_temperature_value, -1.5f));

    cout << "all Non-NASA temperature tests passed" << endl;
}
