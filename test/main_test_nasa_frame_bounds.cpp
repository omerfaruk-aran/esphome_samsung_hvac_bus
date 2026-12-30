#include "test_stuff.h"
#include "../components/samsung_ac/protocol_nasa.h"
using namespace esphome::samsung_ac;

namespace esphome { namespace samsung_ac {
uint16_t crc16(std::vector<uint8_t> &data, int startIndex, int length);
} }

std::vector<uint8_t> frame(uint8_t count, std::vector<uint8_t> payload)
{
    std::vector<uint8_t> data = {0x32, 0, 0, 0x20, 0, 1, 0xb0, 0, 0xff, 0xc0, 0x14, 1, count};
    data.insert(data.end(), payload.begin(), payload.end());
    auto size = data.size() + 1;
    data[1] = size >> 8;
    data[2] = size & 255;
    auto crc = crc16(data, 3, size - 4);
    data.push_back(crc >> 8);
    data.push_back(crc & 255);
    data.push_back(0x34);
    return data;
}

int main()
{
    Packet p;
    auto check = [&](uint8_t count, std::vector<uint8_t> payload, bool valid)
    {
        auto f = frame(count, payload);
        auto r = p.decode(f);
        assert(r.type == (valid ? DecodeResultType::Processed : DecodeResultType::Discard));
        assert(r.bytes == f.size());
    };
    check(0, {}, true);
    check(1, {}, false);
    check(1, {0x40}, false);
    check(1, {0x40, 0x00}, false);
    check(1, {0x40, 0x00, 1}, true);
    check(1, {0x42, 0x04, 0x00}, false);
    check(1, {0x42, 0x04, 0, 1}, true);
    check(1, {0x84, 0x14, 0, 0, 0}, false);
    check(1, {0x84, 0x14, 0, 0, 0, 1}, true);
    check(2, {0x40, 0, 1}, false);
    check(0, {0x40, 0, 1}, false);
    check(1, {0x40, 0, 1, 0}, false);
    check(2, {0x40, 0, 1, 0x42, 4, 0, 1}, true);
    check(2, {0x46, 0x1e, 0, 1, 0x40, 0, 1}, false);
    check(1, {0x46, 0x1e}, true);
    std::vector<uint8_t> buffer(257, 0xaa);
    buffer[0] = 0x46; buffer[1] = 0x1e;
    check(1, buffer, true);
    assert(p.messages[0].structure.size == 255 && p.messages[0].structure.data[254] == 0xaa);
    buffer.push_back(0);
    check(1, buffer, false);
    // A malformed frame followed by a valid one consumes only the malformed frame.
    auto bad = frame(1, {0x40, 0});
    auto good = frame(1, {0x40, 0, 1});
    auto length = bad.size();
    bad.insert(bad.end(), good.begin(), good.end());
    auto r = p.decode(bad);
    assert(r.type == DecodeResultType::Discard && r.bytes == length);
    bad.erase(bad.begin(), bad.begin()+length);
    assert(p.decode(bad).type == DecodeResultType::Processed);
    std::cout << "NASA frame bounds tests passed\n";
}
