// Tests for the alt mode (preset) that Non-NASA indoor units report in Cmd23.
// The Cmd23 and Cmd20 frames are logged ones from AR09RXWXCWKNEU indoor units on an AJ080RCJ4EG.
// Also: the identification that indoor units send in Cmd28.
#include <cmath>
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

// Cmd28 of an indoor unit: its option codes and rated capacity, which the component writes to the
// log. Logged frames of an AR09RXWXCWKNEU (unit 01) and an AR12RXWXCWKNEU (unit 00).
static void test_identification()
{
    DebugTarget target;
    assert(non_nasa_identification("01") == nullptr);

    // Product option code: first half on page 0, second half on page 1
    feed(target, "3201c82800110c75ae920001b434");
    assert(non_nasa_identification("01")->option_codes[0] == "");
    feed(target, "3201c82801172970514d0001b334");
    assert(non_nasa_identification("01")->option_codes[0] == "011C05-17EA29-271920-3715D4");

    // Codes 2 and 3 were never written on this unit
    feed(target, "3201c82800ffffffffff00021c34");
    feed(target, "3201c82801ffffffffff00021d34");
    assert(non_nasa_identification("01")->option_codes[1] == "");

    // Rated capacity: 2.5 kW cooling, 3.2 kW heating
    assert(std::isnan(non_nasa_identification("01")->rated_cooling_kw));
    feed(target, "3201c82802001900200e0e06dc34");
    assert(non_nasa_identification("01")->rated_cooling_kw == 2.5f);
    assert(non_nasa_identification("01")->rated_heating_kw == 3.2f);

    // Another unit, with a second option code
    feed(target, "3200c82800110855aeb60001b534");
    feed(target, "3200c82801272373714d0001ab34");
    feed(target, "3200c8280002000000000002e034");
    feed(target, "3200c82801000001009700027534");
    feed(target, "3200c82802002300230e0e06e434");
    assert(non_nasa_identification("00")->option_codes[0] == "011805-15EA6B-272323-3717D4");
    assert(non_nasa_identification("00")->option_codes[1] == "020000-100000-200001-300079");
    assert(non_nasa_identification("00")->rated_cooling_kw == 3.5f);
    assert(non_nasa_identification("00")->rated_heating_kw == 3.5f);
    assert(non_nasa_identification("01")->option_codes[0] == "011C05-17EA29-271920-3715D4");

    // The same layout from the outdoor unit (CmdC9 of a single split) is not an indoor unit's Cmd28
    assert(non_nasa_identification("c8") == nullptr);

    // Software versions. The values are logged ones (the frames around them are built): the
    // indoor units of the multi split send 93 4a 82 08 in Cmd21 sub-page 0, its outdoor unit
    // 82 00 93 14 on page 1 of CmdF8
    assert(non_nasa_identification("01")->software == "");
    feed(target, "3201c82103000040934a8208f834");
    assert(non_nasa_identification("01")->software == "934A of 2018-02-01, revision 0");
    feed(target, "32c800f801820093140050016534");
    assert(non_nasa_identification("c8")->software == "2080A of 2019-03-14");
    {
        bool indoor = false, outdoor = false;
        for (const auto &line : non_nasa_identification_report())
        {
            indoor = indoor || (line.find("Unit 01: ") == 0 && line.find("software 934A of 2018-02-01") != string::npos);
            outdoor = outdoor || (line.find("Unit c8: ") == 0 && line.find("software 2080A of 2019-03-14") != string::npos);
        }
        assert(indoor && outdoor);
    }
    // Page 2 of a single split (logged): the date field holds no date there, nothing is kept
    feed(target, "32c800f80278a0a007007b172134");
    assert(non_nasa_identification("c8")->inverter_software == "");

    // A year digit above 9 (frames from a log of an AJ036JCJ5CH/AA): counted from 2010 like the others
    feed(target, "32c800f8014881eb260010012434");
    assert(non_nasa_identification("c8")->software == "1160B of 2024-11-26");
    feed(target, "32c800f8025850dc2600ea230934");
    assert(non_nasa_identification("c8")->inverter_software == "1413A of 2023-12-26");
}

int main(int argc, char *argv[])
{
    test_identification();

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
