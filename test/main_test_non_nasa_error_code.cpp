// Tests for the error code that Non-NASA outdoor units report in CmdF0.
// The frames are logged ones from the outdoor unit of a single split (indoor AR12RXWXCWKNEU).
#include "test_stuff.h"
#include "../components/samsung_ac/protocol_non_nasa.h"

using namespace std;
using namespace esphome::samsung_ac;

// Running at 76 Hz, no error
static const string CMDF0_NO_ERROR = "32c800f0004c4c4c524000006634";
// Stopped while the indoor unit displayed E554: bytes 10-11 are 0x022a = 554
static const string CMDF0_E554 = "32c800f0000000004f40022a1f34";

// Not a logged frame: a code in byte 10 with byte 11 zero keeps the value it had before
static const string CMDF0_ONE_BYTE = "32c800f000000000004005007d34";

static void feed(DebugTarget &target, const string &hex)
{
    auto bytes = hex_to_bytes(hex);
    assert(process_data(bytes, &target).type == DecodeResultType::Processed);
}

int main(int argc, char *argv[])
{
    DebugTarget target;

    feed(target, CMDF0_NO_ERROR);
    assert(target.last_set_error_code_address == "c8");
    assert(target.last_set_error_code_value == 0);

    // The whole 16 bit code, not only its high byte (which would read 2)
    feed(target, CMDF0_E554);
    assert(target.last_set_error_code_address == "c8");
    assert(target.last_set_error_code_value == 554);

    feed(target, CMDF0_NO_ERROR);
    assert(target.last_set_error_code_value == 0);

    feed(target, CMDF0_ONE_BYTE);
    assert(target.last_set_error_code_value == 5);

    cout << "all Non-NASA error code tests passed" << endl;
}
