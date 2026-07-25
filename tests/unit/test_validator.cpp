#include <hft/utils/validator.hpp>
#include <iostream>
#include <cassert>
#include <string>

using namespace std;
using namespace hft::core;

void test_client_validation() {
    cout << "[Unit Test] Client Validation\n";
    OrderValidator<ProductionTraits> validator;
    validator.register_client(10);
    validator.register_client(55);

    assert(validator.validate_client(10) == true);
    assert(validator.validate_client(55) == true);
    assert(validator.validate_client(11) == false); // Not registered
    assert(validator.validate_client(0) == false);
    cout << "  -> Passed\n";
}

void test_price_qty_sanity() {
    cout << "[Unit Test] Price & Qty Sanity (Branchless Arithmetic)\n";
    OrderValidator<ProductionTraits> validator;
    
    // valid
    assert(validator.validate_qty_price(1, 1) == true);
    assert(validator.validate_qty_price(100, 1000) == true);
    assert(validator.validate_qty_price(ProductionTraits::MaxQuantity, ProductionTraits::MaxPrice) == true);

    // invalid qty (0 or > MAX)
    assert(validator.validate_qty_price(0, 100) == false); // underflow test
    assert(validator.validate_qty_price(ProductionTraits::MaxQuantity + 1, 100) == false);

    // invalid price (0 or > MAX)
    assert(validator.validate_qty_price(100, 0) == false); // underflow test
    assert(validator.validate_qty_price(100, ProductionTraits::MaxPrice + 1) == false);

    cout << "  -> Passed\n";
}

void test_symbol_validation() {
    cout << "[Unit Test] Symbol Validation (uint64_t Binary Search)\n";
    OrderValidator<ProductionTraits> validator;
    
    string aapl = "AAPL    ";
    string tsla = "TSLA    ";
    string msft = "MSFT    ";
    string invalid = "FAKE    ";

    validator.add_valid_symbol(tsla.c_str());
    validator.add_valid_symbol(aapl.c_str());
    validator.add_valid_symbol(msft.c_str());

    assert(validator.validate_symbol(aapl.c_str()) == true);
    assert(validator.validate_symbol(msft.c_str()) == true);
    assert(validator.validate_symbol(tsla.c_str()) == true);
    assert(validator.validate_symbol(invalid.c_str()) == false);

    cout << "  -> Passed\n";
}

void test_duplicate_detection() {
    cout << "[Unit Test] Duplicate Order ID Detection\n";
    OrderValidator<ProductionTraits> validator;

    // First time should pass and mark as seen
    assert(validator.validate_and_mark_order_id(12345) == true);
    assert(validator.validate_and_mark_order_id(99999) == true);
    assert(validator.validate_and_mark_order_id(0) == true);
    
    // Second time should fail
    assert(validator.validate_and_mark_order_id(12345) == false);
    assert(validator.validate_and_mark_order_id(99999) == false);
    assert(validator.validate_and_mark_order_id(0) == false);

    // Out of bounds ID should fail immediately
    assert(validator.validate_and_mark_order_id(ProductionTraits::MaxOrderIds + 1) == false);

    cout << "  -> Passed\n";
}

void test_timestamp_sanity() {
    cout << "[Unit Test] Timestamp State Validation\n";
    OrderValidator<ProductionTraits> validator;

    uint64_t current = 1000'000'000;
    
    // Valid: recent order
    assert(validator.validate_timestamp(current - 1000, current) == true);
    
    // Invalid: order from the future
    assert(validator.validate_timestamp(current + 1000, current) == false);
    
    // Invalid: stale order (older than 500,000,000 ns)
    assert(validator.validate_timestamp(current - 600'000'000, current) == false);

    cout << "  -> Passed\n";
}

int main() {
    test_client_validation();
    test_price_qty_sanity();
    test_symbol_validation();
    test_duplicate_detection();
    test_timestamp_sanity();
    
    cout << "All Validator Unit Tests Passed!\n";
    return 0;
}
