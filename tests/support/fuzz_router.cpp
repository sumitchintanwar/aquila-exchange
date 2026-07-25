#include <cstdint>
#include <cstddef>
#include <fuzzer/FuzzedDataProvider.h>
#include <hft/net/sharded_router.hpp>
#include <hft/utils/config.hpp>

using namespace std;

using namespace hft::core;

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *Data, size_t Size) {
    FuzzedDataProvider fdp(Data, Size);
    
    ShardedRouter<ProductionTraits> router;
    
    while (fdp.remaining_bytes() > 0) {
        uint64_t symbol = fdp.ConsumeIntegral<uint64_t>();
        
        uint32_t target_shard = router.get_shard_id(symbol);
        
        // Validate boundary
        if (target_shard >= ProductionTraits::NumShards) {
            __builtin_trap();
        }
    }
    
    return 0;
}

#ifndef LIBFUZZER_ENABLED
int main() {
    uint8_t dummy_data[] = {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09};
    LLVMFuzzerTestOneInput(dummy_data, sizeof(dummy_data));
    return 0;
}
#endif
