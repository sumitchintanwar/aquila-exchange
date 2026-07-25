#include <cstdint>
#include <cstddef>
#include <hft/net/tcp_framer.hpp>
#include <vector>

using namespace std;

using namespace hft::core;

struct FuzzHeader {
    uint16_t length;
    uint16_t get_length() const { return length; }
};

// libFuzzer entry point
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *Data, size_t Size) {
    if (Size == 0) return 0;

    // Simulate network socket receiving fragmented malformed chunks
    TCPFramer<FuzzHeader> framer(4096, [](const FuzzHeader&, const uint8_t*) {
        // Just drop the parsed message (we only care if the framer segfaults/overflows)
    });
    
    // We can simulate multiple recv() calls by chunking the fuzzer input
    size_t chunk_size = (Data[0] % 64) + 1; // 1 to 64 bytes per recv
    size_t offset = 1;

    while (offset < Size) {
        size_t current_chunk = min(chunk_size, Size - offset);
        
        // This exercises the ring buffer append, bounds checking, and message parsing logic
        framer.ingest(reinterpret_cast<const uint8_t*>(Data + offset), current_chunk);
        
        offset += current_chunk;
    }

    return 0;
}

#ifndef LIBFUZZER_ENABLED
int main() {
    uint8_t dummy_data[] = {0x0A, 0x01, 0x02, 0x03, 0x04};
    LLVMFuzzerTestOneInput(dummy_data, sizeof(dummy_data));
    return 0;
}
#endif
