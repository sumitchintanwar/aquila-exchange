#pragma once

#include <hft/storage/wal_format.hpp>
#include <hft/utils/crc32.hpp>
#include <fstream>
#include <string>
#include <vector>
#include <iostream>

namespace hft::core {

struct ReplayEntry {
    WalEntryHeader header;
    std::vector<uint8_t> payload;
};

/**
 * @brief Recovers WAL files and enforces strict cryptographic hash chaining
 */
class WalReplayer {
public:
    explicit WalReplayer(const std::string& filepath) : filepath_(filepath) {}

    /**
     * @brief Parses the entire WAL and extracts valid entries.
     * Halts immediately if it detects a broken hash chain or torn write.
     */
    std::vector<ReplayEntry> replay() {
        std::vector<ReplayEntry> valid_entries;
        std::ifstream file_(filepath_, std::ios::in | std::ios::binary);
        
        if (!file_.is_open()) {
            return valid_entries; // File doesn't exist, nothing to replay
        }

        // 1. Validate Global File Header
        WalFileHeader file_header;
        file_.read(reinterpret_cast<char*>(&file_header), sizeof(file_header));
        if (file_.gcount() != sizeof(file_header)) {
            std::cerr << "[RECOVERY] File too small to contain header. Halting.\n";
            return valid_entries;
        }

        if (file_header.magic != 0x48465457) {
            std::cerr << "[RECOVERY] FATAL: Invalid WAL Magic Number. Halting.\n";
            return valid_entries;
        }

        uint32_t expected_header_crc = HardwareCRC32::compute(&file_header, sizeof(file_header) - sizeof(uint32_t));
        if (expected_header_crc != file_header.header_checksum) {
            std::cerr << "[RECOVERY] FATAL: Global Header Checksum mismatch. File is corrupted. Halting.\n";
            return valid_entries;
        }

        std::cout << "[RECOVERY] WAL Header validated. Version " << file_header.version << "\n";

        // 2. Read Entries and Validate Hash Chain
        uint32_t last_hash = 0;
        uint64_t expected_gsn = 0;
        bool is_first_message = true;

        while (true) {
            WalEntryHeader header;
            file_.read(reinterpret_cast<char*>(&header), sizeof(header));
            if (file_.gcount() == 0) {
                break; // Clean EOF
            }
            if (file_.gcount() != sizeof(header)) {
                std::cerr << "[RECOVERY] WARNING: Torn Header detected at EOF. Halting replay safely.\n";
                break;
            }

            // GSN Monotonicity Check
            if (!is_first_message && header.gsn != expected_gsn + 1) {
                std::cerr << "[RECOVERY] FATAL: GSN sequence broken (Expected " << expected_gsn + 1 << " got " << header.gsn << "). Hash chain likely broken. Halting.\n";
                break;
            }

            // Read Payload
            std::vector<uint8_t> payload(header.payload_length);
            file_.read(reinterpret_cast<char*>(payload.data()), header.payload_length);
            if (file_.gcount() != header.payload_length) {
                std::cerr << "[RECOVERY] WARNING: Torn Payload detected at EOF. Halting replay safely.\n";
                break;
            }

            // Read Footer
            WalEntryFooter footer;
            file_.read(reinterpret_cast<char*>(&footer), sizeof(footer));
            if (file_.gcount() != sizeof(footer)) {
                std::cerr << "[RECOVERY] WARNING: Torn Footer detected at EOF. Halting replay safely.\n";
                break;
            }

            // 3. Compute Cryptographic Hash Chain
            uint32_t current_hash = HardwareCRC32::compute(&header, sizeof(header), last_hash);
            current_hash = HardwareCRC32::compute(payload.data(), payload.size(), current_hash);

            if (current_hash != footer.crc32) {
                std::cerr << "[RECOVERY] FATAL: Cryptographic Hash Chain broken! Checksum mismatch.\n";
                std::cerr << "           Expected: " << current_hash << " Found: " << footer.crc32 << "\n";
                std::cerr << "           Halting replay exactly before corruption.\n";
                break;
            }

            // Entry is cryptographically verified
            valid_entries.push_back({header, std::move(payload)});
            last_hash = current_hash;
            expected_gsn = header.gsn;
            is_first_message = false;
        }

        std::cout << "[RECOVERY] Successfully recovered " << valid_entries.size() << " contiguous events.\n";
        return valid_entries;
    }

private:
    std::string filepath_;
};

} // namespace hft::core
