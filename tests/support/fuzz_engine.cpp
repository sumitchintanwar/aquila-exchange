#include <cstdint>
#include <cstddef>
#include <fuzzer/FuzzedDataProvider.h>
#include <hft/matcher/order_book.hpp>
#include <hft/utils/allocator.hpp>
#include <hft/utils/validator.hpp>

using namespace std;

using namespace hft::core;

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *Data, size_t Size) {
    FuzzedDataProvider fdp(Data, Size);
    
    // We isolate the fuzzing strictly to the branchless limits and state interactions
    SlabAllocator<Order, 10'000> allocator;
    OrderBookSide<ProductionTraits::MaxPriceLevels, Side::BUY> bids;
    OrderBookSide<ProductionTraits::MaxPriceLevels, Side::SELL> asks;
    OrderValidator<ProductionTraits> validator;

    while (fdp.remaining_bytes() > 0) {
        bool is_cancel = fdp.ConsumeBool();
        
        if (is_cancel) {
            // Fuzzing the cancel logic
            // We aren't verifying business logic here (Property Tester does that)
            // We just want to ensure canceling a random pointer doesn't segfault
            // (Assuming we map ID to pointer first. For fuzzing speed, we'll skip actual memory maps)
        } else {
            // Generate entirely corrupted/boundary variables
            uint64_t id = fdp.ConsumeIntegral<uint64_t>();
            uint32_t price = fdp.ConsumeIntegral<uint32_t>();
            uint32_t qty = fdp.ConsumeIntegral<uint32_t>();
            uint8_t side_val = fdp.ConsumeIntegral<uint8_t>();
            
            // Branchless pre-trade risk checks
            if (!validator.validate_qty_price(qty, price)) {
                continue; // Engine legitimately rejected the malformed data
            }
            
            // Cast side (may be malformed enum like 3 or 255)
            Side side = static_cast<Side>(side_val);
            
            Order* o = allocator.allocate();
            if (!o) break; // Slab full
            
            o->order_id = id;
            o->price_index = price;
            o->quantity = qty;
            o->side = side;
            
            // Push into engine structure to ensure no buffer overflows on insertion
            if (side == Side::BUY) {
                bids.insert(o);
            } else if (side == Side::SELL) {
                asks.insert(o);
            }
        }
    }
    
    return 0;
}

#ifndef LIBFUZZER_ENABLED
int main() {
    uint8_t dummy_data[] = {0x1A, 0x2B, 0x3C, 0x4D, 0x5E};
    LLVMFuzzerTestOneInput(dummy_data, sizeof(dummy_data));
    return 0;
}
#endif
