#include <cstdint>
#include <cstddef>
#include <hft/protocol/ouch_format.hpp>
#include <hft/protocol/ouch_validator.hpp>

using namespace std;

using namespace hft::core::ouch;

// LLVM LibFuzzer Entry Point
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (size < sizeof(EnterOrder)) {
        return 0; // Not enough bytes to map
    }

    // Attempt to map the random bytes to our struct and validate it.
    // If the validator has undefined behavior, buffer overflows, or segmentation faults,
    // the fuzzer will catch it.
    
    const EnterOrder* order = reinterpret_cast<const EnterOrder*>(data);
    
    // This must not crash, regardless of how malformed `data` is.
    OuchValidator::validate_enter_order(order);

    return 0;
}

#ifndef LIBFUZZER_ENABLED
int main() {
    uint8_t dummy_data[] = {0x00, 0x01, 0x02, 0x03, 0x04};
    LLVMFuzzerTestOneInput(dummy_data, sizeof(dummy_data));
    return 0;
}
#endif
