#include <iostream>
#include <cassert>
#include <stdexcept>
#include <hft/utils/state_hash.hpp>
#include <hft/utils/sequence_validator.hpp>
#include <hft/diagnostics/integrity_diagnostics.hpp>

using namespace std;

using namespace hft::core;

void test_StateHashDeterminism() {
    cout << "[Integrity] State Hash Determinism...\n";
    // 1. Two separate hashers representing two separate engines (e.g. Active and Replay)
    StateHasher active_engine;
    StateHasher replay_engine;

    // 2. Define a sequence of mock trades
    struct MockTrade {
        uint64_t gsn;
        uint64_t symbol;
        uint32_t price;
    };

    MockTrade trades[] = {
        {100, 1, 50000},
        {101, 1, 50025},
        {102, 2, 10000}
    };

    // 3. Feed the Active Engine
    for (const auto& t : trades) {
        active_engine.mix(&t, sizeof(t));
    }

    // 4. Feed the Replay Engine
    for (const auto& t : trades) {
        replay_engine.mix(&t, sizeof(t));
    }

    // 5. Mathematical Proof of Determinism
    assert(active_engine.get_hash() == replay_engine.get_hash());
    
    // 6. Prove divergence detection
    MockTrade divergent_trade = {103, 2, 10050};
    replay_engine.mix(&divergent_trade, sizeof(divergent_trade));
    assert(active_engine.get_hash() != replay_engine.get_hash());
}

void test_DetectsSequenceGap() {
    cout << "[Integrity] Detects Sequence Gap...\n";
    SequenceValidator validator(100);

    // 1. Valid Sequence
    validator.validate_next(101); // should not throw
    validator.validate_next(102);
    validator.validate_next(103);

    // 2. Inject Silent Sector Drop (Missing 104)
    bool threw = false;
    try {
        validator.validate_next(105);
    } catch (const runtime_error&) {
        threw = true;
    }
    assert(threw);
}

int main() {
    test_StateHashDeterminism();
    test_DetectsSequenceGap();
    cout << "All Integrity tests passed.\n";
    return 0;
}
