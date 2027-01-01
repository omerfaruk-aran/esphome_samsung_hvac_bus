// Replay real, anonymized NASA frames through the same entry point as the component.
// Expected readings are taken from the notification payloads in the source captures.
#include <cmath>
#include <fstream>
#include "test_stuff.h"
#include "../components/samsung_ac/protocol_nasa.h"

using namespace esphome::samsung_ac;

namespace
{
    struct Series
    {
        size_t count = 0;
        std::vector<float> changes;

        void add(float value)
        {
            ++count;
            if (changes.empty() || changes.back() != value)
                changes.push_back(value);
        }
    };
    using Readings = std::map<std::string, Series>;

    class ReplayTarget : public DebugTarget
    {
    public:
        std::map<std::string, size_t> sources;
        Readings power, setpoint, room, raw_room, humidity, watts, energy, current, voltage;
        size_t transmissions = 0;

        void register_address(const std::string address) override { ++sources[address]; }
        void publish_data(uint8_t, std::vector<uint8_t> &&) override { ++transmissions; }
        void set_power(const std::string address, bool value) override { power[address].add(value); }
        void set_target_temperature(const std::string address, float value) override { setpoint[address].add(value); }
        void set_room_temperature(const std::string address, float value) override { room[address].add(value); }
        void set_custom_sensor(const std::string address, uint16_t message_number, float value) override
        {
            if (message_number == 0x4038)
                humidity[address].add(value);
            else if (message_number == 0x4203)
                raw_room[address].add(value);
        }
        void set_outdoor_instantaneous_power(const std::string &address, float value) override { watts[address].add(value); }
        void set_outdoor_cumulative_energy(const std::string &address, float value) override { energy[address].add(value); }
        void set_outdoor_current(const std::string &address, float value) override { current[address].add(value); }
        void set_outdoor_voltage(const std::string &address, float value) override { voltage[address].add(value); }
    };

    void expect(const Readings &readings, const std::string &address,
                size_t count, const std::vector<float> &changes)
    {
        const auto it = readings.find(address);
        assert(it != readings.end());
        if (it->second.count != count || it->second.changes.size() != changes.size())
        {
            std::cerr << address << ": expected " << count << " readings, got " << it->second.count
                      << "; expected changes:";
            for (auto value : changes)
                std::cerr << " " << value;
            std::cerr << "; actual changes:";
            for (auto value : it->second.changes)
                std::cerr << " " << value;
            std::cerr << "\n";
        }
        assert(it->second.count == count);
        assert(it->second.changes.size() == changes.size());
        for (size_t i = 0; i < changes.size(); ++i)
            assert(std::fabs(it->second.changes[i] - changes[i]) < 0.001f);
    }

    void replay(const std::string &path, size_t frame_count, ReplayTarget &target)
    {
        std::ifstream input(path);
        assert(input.is_open());
        protocol_processing = ProtocolProcessing::Auto;
        size_t frames = 0;
        std::string line;
        while (std::getline(input, line))
        {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            if (line.empty() || line[0] == '#')
                continue;
            assert(line.size() >= 32 && line.size() % 2 == 0);
            assert(line.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos);
            auto bytes = hex_to_bytes(line);
            const auto result = process_data(bytes, &target);
            if (result.type != DecodeResultType::Processed || result.bytes != bytes.size())
                std::cerr << path << ": failed to decode frame " << frames + 1 << "\n";
            assert(result.type == DecodeResultType::Processed);
            assert(result.bytes == bytes.size());
            assert(protocol_processing == ProtocolProcessing::NASA);
            ++frames;
        }
        assert(frames == frame_count);
        assert(target.transmissions == 0);
        std::cout << path << ": " << frames << " NASA frames accepted\n";
    }

    void test_aj052()
    {
        ReplayTarget target;
        replay("test/nasa_units/aj052-3-indoor.txt", 499, target);
        const std::map<std::string, size_t> sources = {
            {"10.00.00", 260}, {"20.00.00", 76}, {"20.00.01", 79},
            {"20.00.02", 79}, {"20.ff.ff", 1}, {"ff.ff.ff", 4}
        };
        assert(target.sources == sources);

        // Each indoor unit reports off -> on -> off, with its own setpoint and room readings.
        expect(target.power, "20.00.00", 7, {0, 1, 0});
        expect(target.power, "20.00.01", 8, {0, 1, 0});
        expect(target.power, "20.00.02", 8, {0, 1, 0});
        expect(target.setpoint, "20.00.00", 6, {24, 25});
        expect(target.setpoint, "20.00.01", 7, {21, 22});
        expect(target.setpoint, "20.00.02", 7, {24, 25});
        // The built-in room sensor is 0x4204; keep 0x4203 as an independent raw field.
        expect(target.room, "20.00.00", 2, {22.8f});
        expect(target.room, "20.00.01", 2, {17.8f});
        expect(target.room, "20.00.02", 2, {19.1f});
        expect(target.raw_room, "20.00.00", 17, {227, 226});
        expect(target.raw_room, "20.00.01", 17, {175});
        expect(target.raw_room, "20.00.02", 17, {190});
        expect(target.humidity, "20.00.00", 5, {42});
        expect(target.humidity, "20.00.01", 5, {48});
        expect(target.humidity, "20.00.02", 5, {46, 45});

        // This short capture shows zero outdoor power, not a running-load calibration.
        expect(target.watts, "10.00.00", 4, {0});
        expect(target.energy, "10.00.00", 4, {843047});
        expect(target.current, "10.00.00", 16, {0});
        expect(target.voltage, "10.00.00", 1, {237});
    }

    void test_aj040()
    {
        ReplayTarget target;
        replay("test/nasa_units/aj040-2-indoor.txt", 243, target);
        const std::map<std::string, size_t> sources = {
            {"10.00.00", 170}, {"20.00.00", 36}, {"20.00.01", 37}
        };
        assert(target.sources == sources);

        expect(target.power, "20.00.00", 5, {0, 1, 0});
        expect(target.power, "20.00.01", 6, {1, 0});
        expect(target.setpoint, "20.00.00", 4, {23, 24});
        expect(target.setpoint, "20.00.01", 4, {21, 22});
        expect(target.room, "20.00.00", 1, {21.8f});
        expect(target.room, "20.00.01", 1, {18.3f});
        expect(target.raw_room, "20.00.00", 12, {215});
        expect(target.raw_room, "20.00.01", 12, {181});
        expect(target.humidity, "20.00.00", 3, {40});
        expect(target.humidity, "20.00.01", 3, {47});

        // Protocol callbacks receive raw values; current and energy schema filters
        // are applied downstream (0.1 A and 0.001 kWh respectively).
        expect(target.watts, "10.00.00", 7, {0, 87});
        expect(target.energy, "10.00.00", 7, {365802, 365803});
        expect(target.current, "10.00.00", 11, {0, 9, 13, 0, 3, 0, 3});
        expect(target.voltage, "10.00.00", 1, {243});
    }
}

int main()
{
    test_aj052();
    test_aj040();
    std::cout << "All NASA unit capture tests passed\n";
}
