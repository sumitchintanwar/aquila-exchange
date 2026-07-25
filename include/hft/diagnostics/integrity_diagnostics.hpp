#pragma once

#include <cstdint>
#include <string>
#include <iostream>

namespace hft::core {

enum class IntegrityStatus {
    PRISTINE,
    TORN_WRITE_RECOVERED,
    FATAL_CORRUPTION
};

/**
 * @brief Aggregates the results of the Recovery Pipeline into a human-readable telemetry report
 */
struct IntegrityReport {
    IntegrityStatus snapshot_status = IntegrityStatus::PRISTINE;
    IntegrityStatus wal_status = IntegrityStatus::PRISTINE;
    
    uint64_t snapshot_gsn = 0;
    uint64_t wal_events_replayed = 0;
    uint64_t final_gsn = 0;
    
    uint32_t active_state_hash = 0;
    uint32_t replica_state_hash = 0; // Fetched from Active-Active node
    
    double hydration_time_ms = 0.0;
    double throughput_msg_sec = 0.0;

    void print() const {
        std::cout << "\n==================================================\n";
        std::cout << "        INTEGRITY VERIFICATION DIAGNOSTICS          \n";
        std::cout << "==================================================\n";
        
        std::cout << "[SNAPSHOT] Status: " 
                  << (snapshot_status == IntegrityStatus::PRISTINE ? "PRISTINE" : "CORRUPTED") 
                  << " (GSN: " << snapshot_gsn << ")\n";
        
        std::cout << "[WAL]      Status: ";
        if (wal_status == IntegrityStatus::PRISTINE) std::cout << "PRISTINE\n";
        else if (wal_status == IntegrityStatus::TORN_WRITE_RECOVERED) std::cout << "TORN WRITE TRUNCATED (Safe)\n";
        else std::cout << "FATAL CORRUPTION\n";

        std::cout << "[REPLAY]   Events Processed: " << wal_events_replayed << "\n";
        std::cout << "[REPLAY]   Final GSN:        " << final_gsn << "\n";
        std::cout << "[REPLAY]   Throughput:       " << throughput_msg_sec << " msg/sec\n";
        std::cout << "[REPLAY]   Hydration Time:   " << hydration_time_ms << " ms\n";
        
        std::cout << "\n[DETERMINISM] Local State Hash:   " << active_state_hash << "\n";
        if (replica_state_hash != 0) {
            std::cout << "[DETERMINISM] Replica State Hash: " << replica_state_hash << "\n";
            if (active_state_hash == replica_state_hash) {
                std::cout << "[DETERMINISM] STATUS: PERFECT SYNC\n";
            } else {
                std::cout << "[DETERMINISM] STATUS: FATAL DIVERGENCE\n";
            }
        } else {
            std::cout << "[DETERMINISM] STATUS: REPLICA UNREACHABLE (Verify Manually)\n";
        }
        std::cout << "==================================================\n\n";
    }
};

} // namespace hft::core
