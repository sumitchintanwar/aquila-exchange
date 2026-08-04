#include <iostream>
#include <cassert>
#include <cstring>
#include <hft/risk/risk_gateway.hpp>

using namespace std;

using namespace hft::core::risk;
using namespace hft::core::ouch;

struct RiskGatewayTestContext {
    PreTradeRiskGateway gateway;
    uint8_t client_id = 1;
    uint32_t symbol_id = 42;

    RiskGatewayTestContext() {
        // Setup Client Profile
        RiskProfile& profile = gateway.get_profile(client_id);
        profile.max_shares_per_order = 10000;
        profile.max_notional_per_order = 1'000'000'000; // $100k
        profile.max_net_long_position = 50000;
        profile.max_net_short_position = 50000;
        profile.current_position = 0;
        gateway.get_profile_cold(client_id).authorized_symbols[symbol_id] = true;

        // Setup Rate Limiter (100 orders per second)
        // Clock freq = 1,000,000 ticks per second
        gateway.get_rate_limiter(client_id).configure(10, 100, 1000000);
        
        // Setup Market Data (LTP = $50.00)
        gateway.update_ltp(symbol_id, 500000); 
    }
    
    EnterOrder build_order(const char* token, uint32_t shares, uint32_t price, char side = 'B') {
        EnterOrder order{};
        memcpy(order.token, token, 14);
        set_shares(&order, shares);
        set_price(&order, price);
        order.side = side;
        return order;
    }
};

void test_ValidOrderPasses() {
    cout << "[Risk] Valid Order Passes...\n";
    RiskGatewayTestContext ctx;
    auto order = ctx.build_order("TOK_1         ", 100, 500000);
    assert(ctx.gateway.validate_order(ctx.client_id, &order, ctx.symbol_id, 100) == '\0');
    assert(ctx.gateway.get_profile(ctx.client_id).current_position == 100);
}

void test_FatFingerRejection() {
    cout << "[Risk] Fat Finger Rejection...\n";
    RiskGatewayTestContext ctx;
    // LTP is $50.00. 5% band is $47.50 to $52.50.
    // Client sends an order for $100.00 (Fat Finger)
    auto order = ctx.build_order("TOK_2         ", 100, 1000000);
    assert(ctx.gateway.validate_order(ctx.client_id, &order, ctx.symbol_id, 100) == 'F');
}

void test_DuplicateTokenRejection() {
    cout << "[Risk] Duplicate Token Rejection...\n";
    RiskGatewayTestContext ctx;
    auto order = ctx.build_order("TOK_3         ", 100, 500000);
    assert(ctx.gateway.validate_order(ctx.client_id, &order, ctx.symbol_id, 100) == '\0');
    
    // Send exact same token again
    assert(ctx.gateway.validate_order(ctx.client_id, &order, ctx.symbol_id, 200) == 'D');
}

void test_RateLimiting() {
    cout << "[Risk] Rate Limiting...\n";
    RiskGatewayTestContext ctx;
    auto order = ctx.build_order("TOK_X         ", 100, 500000);
    
    // Capacity is 10. Blast 10 orders at the exact same clock tick.
    for (int i = 0; i < 10; ++i) {
        order.token[4] = 'A' + i; // Change token to avoid duplicate check
        assert(ctx.gateway.validate_order(ctx.client_id, &order, ctx.symbol_id, 1000) == '\0');
    }
    
    // The 11th order in the same millisecond should breach the rate limit
    order.token[4] = 'Z';
    assert(ctx.gateway.validate_order(ctx.client_id, &order, ctx.symbol_id, 1001) == 'R');
}

void test_PositionLimitRejection() {
    cout << "[Risk] Position Limit Rejection...\n";
    RiskGatewayTestContext ctx;
    // Disable Fat Finger check by resetting LTP to 0
    ctx.gateway.update_ltp(ctx.symbol_id, 0);
    
    // Max long is 50,000. Send an order for 60,000. Price is 1000 to not exceed Notional Limit.
    auto order = ctx.build_order("TOK_BIG       ", 60000, 1000);
    assert(ctx.gateway.validate_order(ctx.client_id, &order, ctx.symbol_id, 100) == 'Q'); // Hit max shares first!
    
    // Let's raise max shares to test position limit
    ctx.gateway.get_profile(ctx.client_id).max_shares_per_order = 100000;
    
    assert(ctx.gateway.validate_order(ctx.client_id, &order, ctx.symbol_id, 100) == 'M'); // Hit Position Limit
}

int main() {
    test_ValidOrderPasses();
    test_FatFingerRejection();
    test_DuplicateTokenRejection();
    test_RateLimiting();
    test_PositionLimitRejection();
    cout << "All Risk tests passed.\n";
    return 0;
}
