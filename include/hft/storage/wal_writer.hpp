#pragma once

#include <hft/storage/wal_format.hpp>
#include <hft/utils/crc32.hpp>
#include <string>
#include <stdexcept>
#include <iostream>
#include <cstring>
#include <cstdio>

#ifdef _WIN32
#include <io.h>
#define FSYNC _commit
#define FILENO _fileno
#else
#include <unistd.h>
#define FSYNC fdatasync
#define FILENO fileno
#endif

namespace hft::core {

enum class FlushPolicy {
    SYNC,       // Flush to OS and Disk immediately (slow)
    BATCH_100,  // Flush every 100 messages
    ASYNC       // Let OS handle flushing (fastest, risky)
};

/**
 * @brief Synchronous/Batched Disk Writer for WAL.
 * Uses Userspace Gather to group messages into a contiguous block buffer
 * to bypass kernel call overheads and writev() iovec assembly.
 */
class WalWriter {
public:
    WalWriter(const std::string& filepath, FlushPolicy policy) 
        : filepath_(filepath), policy_(policy), msg_count_(0), last_hash_(0), block_offset_(0) {
        
        file_ = std::fopen(filepath.c_str(), "ab");
        
        if (!file_) {
            throw std::runtime_error("Failed to open WAL file: " + filepath);
        }

        // If file is new (size 0), write global header
        std::fseek(file_, 0, SEEK_END);
        if (std::ftell(file_) == 0) {
            WalFileHeader header;
            header.file_id = 1;
            header.creation_timestamp = 0; // In production, use rdtsc or wall clock
            header.header_checksum = HardwareCRC32::compute(&header, sizeof(header) - sizeof(uint32_t));
            
            std::fwrite(&header, 1, sizeof(header), file_);
            std::fflush(file_);
            FSYNC(FILENO(file_));
        }
    }

    ~WalWriter() {
        if (file_) {
            flush_block();
            std::fflush(file_);
            FSYNC(FILENO(file_));
            std::fclose(file_);
        }
    }

    uint32_t append(uint64_t gsn, uint64_t timestamp, WalMessageType type, const void* payload, uint32_t payload_length) {
        WalEntryHeader header;
        header.gsn = gsn;
        header.timestamp = timestamp;
        header.payload_length = payload_length;
        header.type = type;

        // Compute Cryptographic Hash Chain
        uint32_t current_hash = HardwareCRC32::compute(&header, sizeof(header), last_hash_);
        current_hash = HardwareCRC32::compute(payload, payload_length, current_hash);
        last_hash_ = current_hash; 

        WalEntryFooter footer;
        footer.crc32 = current_hash;

        size_t total_len = sizeof(header) + payload_length + sizeof(footer);

        // If buffer doesn't have enough space, flush it first
        if (block_offset_ + total_len > sizeof(block_buffer_)) {
            flush_block();
        }

        // Userspace gather: Group messages into contiguous block to avoid writev overhead
        if (total_len <= sizeof(block_buffer_)) {
            std::memcpy(block_buffer_ + block_offset_, &header, sizeof(header));
            block_offset_ += sizeof(header);
            
            std::memcpy(block_buffer_ + block_offset_, payload, payload_length);
            block_offset_ += payload_length;
            
            std::memcpy(block_buffer_ + block_offset_, &footer, sizeof(footer));
            block_offset_ += sizeof(footer);
        } else {
            // Fallback for massive payloads
            flush_block();
            std::fwrite(&header, 1, sizeof(header), file_);
            std::fwrite(payload, 1, payload_length, file_);
            std::fwrite(&footer, 1, sizeof(footer), file_);
        }

        msg_count_++;
        
        // Apply Flush Policy
        if (policy_ == FlushPolicy::SYNC) {
            flush_block();
            std::fflush(file_);
            FSYNC(FILENO(file_));
        } else if (policy_ == FlushPolicy::BATCH_100 && (msg_count_ % 100 == 0)) {
            flush_block();
            std::fflush(file_);
            FSYNC(FILENO(file_));
        }

        return current_hash;
    }

    void flush_block() {
        if (block_offset_ > 0) {
            std::fwrite(block_buffer_, 1, block_offset_, file_);
            block_offset_ = 0;
        }
    }

    void flush() {
        if (file_) {
            flush_block();
            std::fflush(file_);
            FSYNC(FILENO(file_));
        }
    }

private:
    std::string filepath_;
    FILE* file_;
    
    // 64KB Block Buffer for Userspace Gathering (Vectorized Writes equivalent)
    alignas(64) char block_buffer_[65536];
    size_t block_offset_;
    
    FlushPolicy policy_;
    uint64_t msg_count_;
    uint32_t last_hash_;
};

} // namespace hft::core
