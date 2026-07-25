#pragma once

#include <cstdint>
#include <stdexcept>
#include <iostream>

namespace hft::core {

/**
 * @brief Validates absolute Global Sequence Number (GSN) monotonicity to instantly
 * detect Silent Sector Drops from physical storage controllers.
 */
class SequenceValidator {
public:
    explicit SequenceValidator(uint64_t initial_gsn = 0) 
        : expected_gsn_(initial_gsn), is_first_(true) {}

    /**
     * @brief Validates that the incoming GSN is exactly expected_gsn + 1
     * @throws std::runtime_error if a sequence gap is detected
     */
    void validate_next(uint64_t incoming_gsn) {
        if (is_first_) {
            expected_gsn_ = incoming_gsn;
            is_first_ = false;
            return;
        }

        if (incoming_gsn != expected_gsn_ + 1) {
            std::cerr << "[VALIDATOR] FATAL: Sequence Gap Detected!\n";
            std::cerr << "            Expected GSN: " << expected_gsn_ + 1 << "\n";
            std::cerr << "            Received GSN: " << incoming_gsn << "\n";
            std::cerr << "            Cause: Silent Sector Drop or Corrupted WAL Hash Chain.\n";
            throw std::runtime_error("Sequence Monotonicity Violation");
        }

        expected_gsn_ = incoming_gsn;
    }

    [[nodiscard]] uint64_t get_expected_gsn() const {
        return expected_gsn_ + 1;
    }

private:
    uint64_t expected_gsn_;
    bool is_first_;
};

} // namespace hft::core
