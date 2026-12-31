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

// Readings published as custom sensors under (command << 8) | byte. Logged frames of the same
// multi split (board cc, indoor units 00 and 03) and of an AR12RXWXCWKNEU single split.
static float custom(DebugTarget &target, const string &key)
{
    assert(target.last_custom_sensor_values.count(key) == 1);
    return target.last_custom_sensor_values[key];
}

static void test_more_readings()
{
    DebugTarget target;

    // Cmd24: 45 % relative humidity, under the number of the NASA humidity (0x4038 = 16440)
    feed(target, "3200c82400000000002d0000c134");
    assert(custom(target, "00/16440") == 45.0f);
    // Out-of-range humidity must not replace a valid percent reading.
    feed(target, "3200c8240000000000ff00001334");
    assert(custom(target, "00/16440") == 45.0f);

    // Cmd40: capacity 27, level 5 (0x4009 = 16393, 0x400B = 16395)
    feed(target, "3200c84020000000601b00459634");
    assert(custom(target, "00/16393") == 27.0f);
    assert(custom(target, "00/16395") == 5.0f);

    // Cmd23: fan at 850 rpm (0x2307 = 8967)
    feed(target, "3201c8231000005500000003ac34");
    assert(custom(target, "01/8967") == 850.0f);

    // Cmd1C page 2: filter run time. 0x2710 = 10000 counts = 1000 h (0x1C29 = 7209)
    feed(target, "3200c81c026e5af9002710002c34");
    assert(near(custom(target, "00/7209"), 1000.0f));
    feed(target, "3201c81c026e5c5b000032008c34");
    assert(near(custom(target, "01/7209"), 5.0f));

    // Cmd1C pages 7 and 8: error history E161, E161, E559, E161, E161
    feed(target, "3200c81c07016101610559008f34");
    feed(target, "3200c81c0801610000000161dc34");
    assert(custom(target, "00/7285") == 161.0f); // 0x1C75
    assert(custom(target, "00/7287") == 161.0f); // 0x1C77
    assert(custom(target, "00/7289") == 559.0f); // 0x1C79
    assert(custom(target, "00/7301") == 161.0f); // 0x1C85
    assert(custom(target, "00/7306") == 161.0f); // 0x1C8A

    // Board cc: gas pipes of ports D to A (0x1604 ... 0x160A), liquid pipes (0x1706 ... 0x170A, 0x1804)
    feed(target, "32ccc8160088008900a00054e734");
    assert(near(custom(target, "cc/5636"), 13.6f));
    assert(near(custom(target, "cc/5638"), 13.7f));
    assert(near(custom(target, "cc/5640"), 16.0f));
    assert(near(custom(target, "cc/5642"), 8.4f));
    feed(target, "32ccc817fe0c009e009e00a44534");
    assert(target.last_custom_sensor_values.count("cc/5892") == 0); // 0x1704: no sensor (fe0c)
    assert(near(custom(target, "cc/5894"), 15.8f));
    assert(near(custom(target, "cc/5896"), 15.8f));
    assert(near(custom(target, "cc/5898"), 16.4f));
    feed(target, "32ccc8180096fe0c000000007834");
    assert(near(custom(target, "cc/6148"), 15.0f));

    // CmdF3 of the multi split: total capacity request 0 (0xF305 = 62213) and its own DC link voltage
    feed(target, "32c801f35a000281169f27004d34");
    assert(custom(target, "c8/62213") == 0.0f);
    assert(target.last_set_outdoor_voltage_value == 318.0f);
    // ... so a CmdF4 does not replace it
    feed(target, "32c800f43d00a20000000000a334");
    assert(target.last_set_outdoor_voltage_value == 318.0f);
}

// A single split leaves the voltage of CmdF3 at 0 and sends the DC link in CmdF4
static void test_voltage_from_cmdf4()
{
    DebugTarget target;
    target.last_set_outdoor_voltage_address = "";
    feed(target, "32c800f43d00a20000000000a334");
    assert(target.last_set_outdoor_voltage_address == ""); // not before a CmdF3 without voltage
    feed(target, "32c800f34e1e0230160000004f34");
    assert(target.last_set_outdoor_voltage_address == "");
    assert(custom(target, "c8/62213") == 30.0f);
    feed(target, "32c800f43d00a20000000000a334");
    assert(target.last_set_outdoor_voltage_address == "c8");
    assert(target.last_set_outdoor_voltage_value == 324.0f);

    // If a real Cmd8D reading arrives, F4 must not overwrite it before the next F3.
    feed(target, "32c8008d0000000064003c001d34");
    assert(target.last_set_outdoor_voltage_value == 120.0f);
    feed(target, "32c800f43d00a20000000000a334");
    assert(target.last_set_outdoor_voltage_value == 120.0f);
}

// A single split (outdoor RC071DHXEA, frames reported in issue 351) whose CmdF3 voltage byte is 1
// while it runs: that is no voltage, so the DC link keeps coming from CmdF4 (0xa6 = 332 V).
static void test_cmdf3_voltage_byte_is_no_voltage()
{
    DebugTarget target;
    const uint32_t before = esphome::test_millis_value;
    esphome::test_millis_value += 600000; // the Cmd8D of the test above no longer counts
    target.last_set_outdoor_voltage_address = "";
    feed(target, "32c800f3523d012f1c0100006734"); // 2.8 A, voltage byte 01
    assert(target.last_set_outdoor_voltage_address == "");
    feed(target, "32c800f43700a600016d0000c134");
    assert(target.last_set_outdoor_voltage_address == "c8");
    assert(target.last_set_outdoor_voltage_value == 332.0f);
    feed(target, "32c800f3523d012f1c0100006734");
    assert(target.last_set_outdoor_voltage_value == 332.0f); // not replaced by 2 V

    // Later log of the same unit across a start and a stop. Standby: the byte is 0 and the
    // inverter is off, CmdF4 reads 12 V. Running at 2.5 A: 322 V. After the stop the byte stays 1
    // and CmdF4 shows the DC link still up.
    feed(target, "32c800f35200001d000000007434");
    feed(target, "32c800f437000600016900006534");
    assert(target.last_set_outdoor_voltage_value == 12.0f);
    feed(target, "32c800f3523d2128190100004534");
    assert(target.last_set_outdoor_voltage_value == 12.0f);
    feed(target, "32c800f43700a10001720000d934");
    assert(target.last_set_outdoor_voltage_value == 322.0f);
    feed(target, "32c800f35200001c000100007434");
    assert(target.last_set_outdoor_voltage_value == 322.0f);
    feed(target, "32c800f43700a400017e0000d034");
    assert(target.last_set_outdoor_voltage_value == 328.0f);
    esphome::test_millis_value = before + 600000;
}

// Readings whose meaning comes from the field definitions of the service software.
static void test_service_software_readings()
{
    DebugTarget target;

    // Indoor unit 00 of a single split while heating (logged): the unit asks for the compressor
    // (byte 9 bits 0x0c), no defrost, no fault
    feed(target, "3200c8204f4a58f8810c00599934");
    assert(custom(target, "00/8200") == 0.0f); // 0x2008 defrost
    assert(custom(target, "00/8201") == 1.0f); // 0x2009 asks for the compressor
    assert(custom(target, "00/8202") == 0.0f); // 0x200A fault mask
    assert(target.last_set_mode_mode == Mode::Heat);

    // The same frame with the defrost bit (byte 8 bit 0x10) and the pipe sensor fault (byte 10
    // bit 0x02), built: the mode stays heating
    feed(target, "3200c8204f4a58f8910c02598b34");
    assert(custom(target, "00/8200") == 1.0f);
    assert(custom(target, "00/8202") == 2.0f);
    assert(target.last_set_mode_mode == Mode::Heat);

    // A unit that is satisfied (logged, multi split): filter sign only
    feed(target, CMD20_UNIT_00);
    assert(custom(target, "00/8201") == 0.0f);

    // Outdoor unit of that single split (logged): fan at 780 rpm, four-way valve switched (heating)
    feed(target, "32c800f0003c3c3c4e4000000a34");
    assert(custom(target, "c8/61448") == 1.0f); // legacy 0xF008 flag
    assert(custom(target, "c8/61680") == 780.0f); // 0xF0F0 RPM
    assert(custom(target, "c8/61449") == 1.0f);   // 0xF009

    // Outdoor unit of the multi split (logged): operating state 4, normal operation; then the
    // same frame with state 5, defrost (built)
    feed(target, "32c801f326120480439f4a001c34");
    assert(custom(target, "c8/62214") == 4.0f); // 0xF306
    feed(target, "32c801f326120580439f4a001d34");
    assert(custom(target, "c8/62214") == 5.0f);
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

    // Fallback: Cmd2F stops coming. Up to the timeout its last values stay ...
    esphome::test_millis_value = 100000;
    feed(target, CMD2F_UNIT_01);
    assert(near(target.last_set_room_temperature_value, 24.0f));
    esphome::test_millis_value = 100000 + 59999;
    target.last_set_room_temperature_address = "";
    target.last_set_indoor_eva_in_temperature_address = "";
    target.last_set_indoor_eva_out_temperature_address = "";
    feed(target, CMD20_UNIT_01);
    assert(target.last_set_room_temperature_address == "");
    assert(target.last_set_indoor_eva_in_temperature_address == "");
    assert(target.last_set_indoor_eva_out_temperature_address == "");
    // ... and after 60 s without Cmd2F the temperatures come from Cmd20 again
    esphome::test_millis_value = 100000 + 60000;
    feed(target, CMD20_UNIT_01);
    assert(target.last_set_room_temperature_address == "01");
    assert(near(target.last_set_room_temperature_value, 24));
    assert(near(target.last_set_indoor_eva_in_temperature_value, 27));
    assert(near(target.last_set_indoor_eva_out_temperature_value, 26));
    // When Cmd2F returns it takes over again
    feed(target, CMD2F_UNIT_01);
    assert(near(target.last_set_indoor_eva_in_temperature_value, 34.1f));
    target.last_set_indoor_eva_in_temperature_address = "";
    feed(target, CMD20_UNIT_01);
    assert(target.last_set_indoor_eva_in_temperature_address == "");

    // The timeout also holds across the wraparound of millis()
    esphome::test_millis_value = 0xFFFFFF00;
    feed(target, CMD2F_UNIT_01);
    esphome::test_millis_value = 0x00000100; // 512 ms later
    target.last_set_room_temperature_address = "";
    feed(target, CMD20_UNIT_01);
    assert(target.last_set_room_temperature_address == "");

    // Invalid readings: fe0c (-50.0, the marker of a missing sensor) as pipe in and 7fff as pipe
    // out are not published, the valid room temperature of the same message is
    esphome::test_millis_value = 500000;
    feed(target, CMD2F_UNIT_01);
    vector<uint8_t> invalid{0x32, 0x01, 0xc8, 0x2f, 0x00, 0xa0, 0x00, 0xf3, 0xfe, 0x0c, 0x7f, 0xff, 0, 0x34};
    for (int i = 1; i < 12; i++)
        invalid[12] ^= invalid[i];
    esphome::test_millis_value = 500000 + 14000;
    target.last_set_indoor_eva_in_temperature_address = "";
    target.last_set_indoor_eva_out_temperature_address = "";
    feed(target, bytes_to_hex(invalid));
    assert(near(target.last_set_room_temperature_value, 24.3f));
    assert(target.last_set_indoor_eva_in_temperature_address == "");
    assert(target.last_set_indoor_eva_out_temperature_address == "");
    // The last valid pipe temperatures stay until they are 60 s old ...
    esphome::test_millis_value = 500000 + 59999;
    feed(target, bytes_to_hex(invalid));
    feed(target, CMD20_UNIT_01);
    assert(target.last_set_indoor_eva_in_temperature_address == "");
    // ... then Cmd20 supplies the pipe temperatures, while the room temperature, still valid
    // in Cmd2F, keeps coming from there
    esphome::test_millis_value = 500000 + 60000;
    target.last_set_room_temperature_address = "";
    feed(target, CMD20_UNIT_01);
    assert(target.last_set_indoor_eva_in_temperature_address == "01");
    assert(near(target.last_set_indoor_eva_in_temperature_value, 27));
    assert(near(target.last_set_indoor_eva_out_temperature_value, 26));
    assert(target.last_set_room_temperature_address == "");

    test_more_readings();
    test_voltage_from_cmdf4();
    test_cmdf3_voltage_byte_is_no_voltage();
    test_service_software_readings();

    cout << "all Non-NASA temperature tests passed" << endl;
}
