#pragma once

#include <cstdint>
#include <iostream>
#include <fstream>
#include <system_error>
#include <filesystem>
#include <random>

namespace hft::core {

enum class ChaosStorageMode {
    NORMAL,
    ENOSPC_DISK_FULL,
    EINTR_PARTIAL_WRITE
};

/**
 * @brief Singleton VFS proxy that intentionally sabotages POSIX file operations 
 * to prove the HFT engine survives hardware degradation.
 * NOTE: In production, all calls to this singleton are compiled away via constexpr.
 */
class ChaosStorageLayer {
public:
    static ChaosStorageLayer& get() {
        static ChaosStorageLayer instance;
        return instance;
    }

    void reset() {
        mode_ = ChaosStorageMode::NORMAL;
        bytes_until_failure_ = 0;
        bytes_to_accept_ = 0;
    }

    void inject_enospc(uint64_t trigger_after_bytes) {
        mode_ = ChaosStorageMode::ENOSPC_DISK_FULL;
        bytes_until_failure_ = trigger_after_bytes;
        std::cout << "[CHAOS VFS] Armed: Disk Full (ENOSPC) after " << trigger_after_bytes << " bytes.\n";
    }

    void inject_partial_write(uint64_t accept_bytes) {
        mode_ = ChaosStorageMode::EINTR_PARTIAL_WRITE;
        bytes_to_accept_ = accept_bytes;
        std::cout << "[CHAOS VFS] Armed: Partial Write (EINTR) accepting only " << accept_bytes << " bytes.\n";
    }

    // Proxy for std::ofstream::write
    int64_t simulated_write(const char* data, size_t length) {
        if (mode_ == ChaosStorageMode::NORMAL) {
            return length; // Simulate success
        }

        if (mode_ == ChaosStorageMode::ENOSPC_DISK_FULL) {
            if (bytes_until_failure_ >= length) {
                bytes_until_failure_ -= length;
                return length;
            } else {
                std::cerr << "[CHAOS VFS] Simulated ENOSPC (Disk Full) Triggered!\n";
                errno = ENOSPC;
                return -1; // Failure
            }
        }

        if (mode_ == ChaosStorageMode::EINTR_PARTIAL_WRITE) {
            std::cerr << "[CHAOS VFS] Simulated EINTR (Partial Write) Triggered. Requested: " 
                      << length << ", Accepting: " << bytes_to_accept_ << "\n";
            mode_ = ChaosStorageMode::NORMAL; // Only trigger once, let subsequent retries succeed
            return bytes_to_accept_;
        }

        return length;
    }

    // Physical corruption vectors (operates on the physical file)
    static void execute_bit_rot(const std::string& filepath, size_t offset) {
        std::fstream file(filepath, std::ios::in | std::ios::out | std::ios::binary);
        file.seekp(offset);
        char corrupted = 0xFF;
        file.write(&corrupted, 1);
        file.flush();
        std::cout << "[CHAOS VFS] Physical Bit-Rot injected at offset " << offset << ".\n";
    }

    static void execute_truncation(const std::string& filepath, size_t keep_bytes) {
        std::filesystem::resize_file(filepath, keep_bytes);
        std::cout << "[CHAOS VFS] Physical Truncation executed. File shrunk to " << keep_bytes << " bytes.\n";
    }

private:
    ChaosStorageLayer() : mode_(ChaosStorageMode::NORMAL), bytes_until_failure_(0), bytes_to_accept_(0) {}
    ChaosStorageMode mode_;
    uint64_t bytes_until_failure_;
    uint64_t bytes_to_accept_;
};

} // namespace hft::core
