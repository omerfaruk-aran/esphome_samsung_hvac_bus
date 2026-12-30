// Replays the logged frames of real Non-NASA systems, one file per system in test/non_nasa_units/,
// and checks the values each frame publishes. The files are the record of how the dialects of
// this protocol differ between models; see test/non_nasa_units/README.md for the format.
//
//   test.exe                  runs every *.txt in test/non_nasa_units (each in its own process,
//                             because the protocol keeps state per address)
//   test.exe <file>           runs one file
//   test.exe --record <file>  prints the file again with every value its frames publish
#include <cmath>
#include <cstdlib>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include "test_stuff.h"
#include "../components/samsung_ac/protocol_non_nasa.h"

using namespace std;
using namespace esphome::samsung_ac;

static string number(float value)
{
    char text[32];
    snprintf(text, sizeof(text), "%.2f", value);
    string result = text;
    result.erase(result.find_last_not_of('0') + 1);
    if (result.back() == '.')
        result.pop_back();
    return result == "-0" ? "0" : result;
}

static const char *mode_name(Mode mode)
{
    switch (mode)
    {
    case Mode::Auto: return "auto";
    case Mode::Cool: return "cool";
    case Mode::Dry: return "dry";
    case Mode::Fan: return "fan";
    case Mode::Heat: return "heat";
    default: return "unknown";
    }
}

static const char *fanmode_name(FanMode mode)
{
    switch (mode)
    {
    case FanMode::Auto: return "auto";
    case FanMode::Low: return "low";
    case FanMode::Mid: return "mid";
    case FanMode::High: return "high";
    case FanMode::Turbo: return "turbo";
    case FanMode::Off: return "off";
    default: return "unknown";
    }
}

// Keeps what the frame fed last has published, as "address name" and the value as text.
class RecordingTarget : public DebugTarget
{
public:
    vector<pair<string, string>> published;

    void note(const string &address, const string &name, const string &value)
    {
        const string key = address + " " + name;
        for (auto &entry : published)
            if (entry.first == key)
            {
                entry.second = value;
                return;
            }
        published.push_back({key, value});
    }

    void publish_data(uint8_t id, std::vector<uint8_t> &&data) override {}
    void ack_data(uint8_t id) override {}
    void register_address(const std::string address) override {}

    void set_power(const std::string address, bool value) override { note(address, "power", value ? "on" : "off"); }
    void set_mode(const std::string address, Mode mode) override { note(address, "mode", mode_name(mode)); }
    void set_fanmode(const std::string address, FanMode fanmode) override { note(address, "fan", fanmode_name(fanmode)); }
    void set_room_temperature(const std::string address, float value) override { note(address, "room_temperature", number(value)); }
    void set_target_temperature(const std::string address, float value) override { note(address, "target_temperature", number(value)); }
    void set_outdoor_temperature(const std::string address, float value) override { note(address, "outdoor_temperature", number(value)); }
    void set_indoor_eva_in_temperature(const std::string address, float value) override { note(address, "eva_in_temperature", number(value)); }
    void set_indoor_eva_out_temperature(const std::string address, float value) override { note(address, "eva_out_temperature", number(value)); }
    void set_error_code(const std::string address, int error_code) override { note(address, "error_code", to_string(error_code)); }
    void set_outdoor_current(const std::string &address, float value) override { note(address, "outdoor_current", number(value)); }
    void set_outdoor_voltage(const std::string &address, float value) override { note(address, "outdoor_voltage", number(value)); }
    void set_outdoor_instantaneous_power(const std::string &address, float value) override { note(address, "outdoor_power", number(value)); }
    void set_outdoor_cumulative_energy(const std::string &address, float value) override { note(address, "outdoor_energy", number(value)); }
    void set_custom_sensor(const std::string address, uint16_t message_number, float value) override
    {
        char name[16];
        snprintf(name, sizeof(name), "0x%04X", message_number);
        note(address, name, number(value));
    }
};

static string trim(const string &text)
{
    const auto first = text.find_first_not_of(" \t\r");
    if (first == string::npos)
        return "";
    return text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
}

static bool is_frame(const string &line)
{
    return line.size() == 28 && line.find_first_not_of("0123456789abcdefABCDEF") == string::npos;
}

static bool same_value(const string &actual, const string &expected)
{
    char *end_actual = nullptr, *end_expected = nullptr;
    const float a = strtof(actual.c_str(), &end_actual), b = strtof(expected.c_str(), &end_expected);
    if (*end_actual == 0 && *end_expected == 0 && !actual.empty() && !expected.empty())
        return fabs(a - b) < 0.011f;
    return actual == expected;
}

static int fail(const string &file, int line_number, const string &message)
{
    cout << file << ":" << line_number << ": " << message << endl;
    return 1;
}

static int run_file(const string &file, bool record)
{
    ifstream input(file);
    if (!input)
        return fail(file, 0, "cannot be read");

    RecordingTarget target;
    bool has_frame = false, has_outdoor = false, has_indoor = false, has_source = false;
    int line_number = 0, frames = 0, checks = 0;
    string raw;
    while (getline(input, raw))
    {
        line_number++;
        const string line = trim(raw);
        const bool indented = !raw.empty() && (raw[0] == ' ' || raw[0] == '\t');

        if (line.empty() || line[0] == '#')
        {
            if (record)
                cout << raw << endl;
            continue;
        }
        if (is_frame(line))
        {
            if (record)
                cout << line << endl;
            target.published.clear();
            auto bytes = hex_to_bytes(line);
            if (process_data(bytes, &target).type != DecodeResultType::Processed)
                return fail(file, line_number, "frame is not accepted (length, start, end or checksum)");
            has_frame = true;
            frames++;
            if (record)
                for (auto &entry : target.published)
                    cout << "    " << entry.first << " = " << entry.second << endl;
            continue;
        }
        if (indented)
        {
            // "    <address> <name> = <value>" or "    <address> <name> none"
            if (record)
                continue; // replaced by what the frame publishes now
            if (!has_frame)
                return fail(file, line_number, "a value before the first frame");
            string key, expected;
            bool none = false;
            const auto equals = line.find('=');
            if (equals != string::npos)
            {
                key = trim(line.substr(0, equals));
                expected = trim(line.substr(equals + 1));
            }
            else if (line.size() > 5 && line.compare(line.size() - 5, 5, " none") == 0)
            {
                key = trim(line.substr(0, line.size() - 5));
                none = true;
            }
            else
                return fail(file, line_number, "expected '<address> <name> = <value>' or '<address> <name> none'");
            const auto found = find_if(target.published.begin(), target.published.end(),
                                       [&](const pair<string, string> &entry) { return entry.first == key; });
            if (none && found != target.published.end())
                return fail(file, line_number, key + " must not be published by this frame, but is " + found->second);
            if (!none && found == target.published.end())
                return fail(file, line_number, key + " is not published by this frame");
            if (!none && !same_value(found->second, expected))
                return fail(file, line_number, key + " is " + found->second + ", expected " + expected);
            checks++;
            continue;
        }
        if (record)
            cout << raw << endl;
        if (line.rfind("wait ", 0) == 0)
        {
            // Seconds that pass on the bridge before the next frame
            esphome::test_millis_value += (uint32_t)(atof(line.substr(5).c_str()) * 1000);
            continue;
        }
        const auto colon = line.find(':');
        if (colon == string::npos || trim(line.substr(colon + 1)).empty())
            return fail(file, line_number, "not a frame, a value, 'wait <seconds>' or '<field>: <text>'");
        const string field = line.substr(0, colon);
        has_outdoor |= field == "outdoor";
        has_indoor |= field == "indoor";
        has_source |= field == "source";
    }
    if (!has_outdoor || !has_indoor || !has_source)
        return fail(file, line_number, "the fields 'outdoor:', 'indoor:' and 'source:' are required");
    if (!record)
    {
        if (checks == 0)
            return fail(file, line_number, "no values to check");
        cout << file << ": " << frames << " frames, " << checks << " values" << endl;
    }
    return 0;
}

int main(int argc, char *argv[])
{
    if (argc == 3 && string(argv[1]) == "--record")
        return run_file(argv[2], true);
    if (argc == 2)
        return run_file(argv[1], false);

    vector<string> files;
    for (auto &entry : filesystem::directory_iterator("test/non_nasa_units"))
        if (entry.path().extension() == ".txt")
            files.push_back(entry.path().string());
    sort(files.begin(), files.end());
    assert(!files.empty());
    for (auto &file : files)
    {
        const string command = string("\"") + argv[0] + "\" \"" + file + "\"";
        if (system(command.c_str()) != 0)
        {
            cout << "FAILED: " << file << endl;
            return 1;
        }
    }
    cout << "all Non-NASA unit samples passed" << endl;
    return 0;
}
