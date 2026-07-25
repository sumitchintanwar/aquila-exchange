#include <iostream>
#include <cassert>
#include <cstddef>
#include <hft/protocol/ouch_format.hpp>
#include <hft/protocol/ouch_validator.hpp>

using namespace std;

using namespace hft::core::ouch;

void test_StructAlignmentProof() {
    cout << "[Ouch Protocol] Struct Alignment Proof...\n";
    // Mathematical proof that our manual padding works perfectly
    
    // EnterOrder offset proof
    assert(offsetof(EnterOrder, shares) == 16); // 4-byte aligned
    assert(offsetof(EnterOrder, price) == 28);  // 4-byte aligned
    
    // OrderAccepted offset proof
    assert(offsetof(OrderAccepted, order_ref_num) == 41); 
    
    // OrderExecuted offset proof
    assert(offsetof(OrderExecuted, execution_price) == 19);
    assert(offsetof(OrderExecuted, match_number) == 24);
}

void test_NetworkByteOrderConversion() {
    cout << "[Ouch Protocol] Network Byte Order Conversion...\n";
    EnterOrder order{};
    set_shares(&order, 100);
    set_price(&order, 50000);
    
    // Ensure the raw memory is big-endian
    // 100 in hex is 0x00000064
    uint8_t* raw_shares = reinterpret_cast<uint8_t*>(&order.shares);
    assert(raw_shares[3] == 0x64);
    
    // Ensure getters reverse it
    assert(get_shares(&order) == 100);
    assert(get_price(&order) == 50000);
}

int main() {
    test_StructAlignmentProof();
    test_NetworkByteOrderConversion();
    cout << "All Ouch tests passed.\n";
    return 0;
}
