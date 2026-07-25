#pragma once

#include <cstdint>
#include <cstddef>
#include <stdexcept>
#include <iostream>
#include <cstring>
#include <functional>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#include <unistd.h>
#endif

using namespace std;


namespace hft::core {

#pragma pack(push, 1)
struct MsgHeader {
    uint16_t length; // Length of the entire message including this header
    uint8_t  msg_type;
};
#pragma pack(pop)

class TCPStreamParser {
public:
    using MessageHandler = function<void(const MsgHeader* header, const uint8_t* payload)>;

    TCPStreamParser(size_t capacity, MessageHandler handler) 
        : capacity_(capacity), handler_(handler), head_(0), tail_(0), memory_(nullptr) {
        
        // Ensure capacity is a multiple of page size
#ifdef _WIN32
        SYSTEM_INFO sysInfo;
        GetSystemInfo(&sysInfo);
        size_t page_size = sysInfo.dwAllocationGranularity;
#else
        size_t page_size = sysconf(_SC_PAGE_SIZE);
#endif
        
        capacity_ = (capacity + page_size - 1) & ~(page_size - 1);
        
        if (!setup_magic_ring_buffer()) {
            cout << "[WARN] Magic Ring Buffer allocation failed. Falling back to linear shift buffer.\n";
            use_fallback_ = true;
            memory_ = new uint8_t[capacity_ * 2]; // Give it some breathing room
        } else {
            cout << "[INFO] Magic Ring Buffer successfully mapped into dual virtual addresses.\n";
        }
    }

    ~TCPStreamParser() {
        if (use_fallback_) {
            delete[] memory_;
        } else {
#ifdef _WIN32
            UnmapViewOfFile(memory_);
            UnmapViewOfFile(memory_ + capacity_);
            CloseHandle(hMap_);
#else
            munmap(memory_, capacity_ * 2);
            close(fd_);
#endif
        }
    }

    uint8_t* get_write_ptr() {
        return memory_ + tail_;
    }

    size_t get_available_write_space() const {
        return capacity_ - (tail_ - head_);
    }

    void commit_written_bytes(size_t bytes) {
        tail_ += bytes;
        parse();
    }

    void reset() {
        head_ = 0;
        tail_ = 0;
    }

private:
    bool setup_magic_ring_buffer() {
#ifdef _WIN32
        hMap_ = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, (DWORD)capacity_, NULL);
        if (!hMap_) return false;

        // Reserve 2x capacity
        uint8_t* reserve = (uint8_t*)VirtualAlloc(NULL, capacity_ * 2, MEM_RESERVE, PAGE_NOACCESS);
        if (!reserve) {
            CloseHandle(hMap_);
            return false;
        }
        VirtualFree(reserve, 0, MEM_RELEASE);

        // Try to map both halves into the reserved space (race condition is theoretically possible here but extremely rare)
        uint8_t* first_half = (uint8_t*)MapViewOfFileEx(hMap_, FILE_MAP_ALL_ACCESS, 0, 0, capacity_, reserve);
        if (!first_half) {
            CloseHandle(hMap_);
            return false;
        }

        uint8_t* second_half = (uint8_t*)MapViewOfFileEx(hMap_, FILE_MAP_ALL_ACCESS, 0, 0, capacity_, reserve + capacity_);
        if (!second_half) {
            UnmapViewOfFile(first_half);
            CloseHandle(hMap_);
            return false;
        }

        memory_ = first_half;
        return true;
#else
        // Simplified Linux memfd fallback to linear for now
        return false;
#endif
    }

    void parse() {
        while (head_ < tail_) {
            size_t available = tail_ - head_;
            if (available < sizeof(MsgHeader)) {
                break; // Partial header
            }

            const MsgHeader* header = reinterpret_cast<const MsgHeader*>(memory_ + head_);
            
            // Handle malformed payloads
            if (header->length > capacity_ || header->length < sizeof(MsgHeader)) {
                cout << "[ERROR] Malformed packet detected! Length: " << header->length << "\n";
                reset(); // Drop state
                return;
            }

            if (available < header->length) {
                break; // Partial payload
            }

            // Zero-copy dispatch
            handler_(header, memory_ + head_ + sizeof(MsgHeader));
            head_ += header->length;
        }

        if (use_fallback_) {
            // Standard linear buffer memmove penalty
            if (head_ > 0 && head_ == tail_) {
                head_ = 0;
                tail_ = 0;
            } else if (tail_ == capacity_ * 2 && head_ > 0) {
                size_t remaining = tail_ - head_;
                memmove(memory_, memory_ + head_, remaining);
                head_ = 0;
                tail_ = remaining;
            }
        } else {
            // Magic Ring Buffer automatic wrap-around
            if (head_ >= capacity_) {
                head_ -= capacity_;
                tail_ -= capacity_;
            }
        }
    }

    size_t capacity_;
    MessageHandler handler_;
    size_t head_;
    size_t tail_;
    uint8_t* memory_;
    bool use_fallback_{false};

#ifdef _WIN32
    HANDLE hMap_{NULL};
#else
    int fd_{-1};
#endif
};

} // namespace hft::core
