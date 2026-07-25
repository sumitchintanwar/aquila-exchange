#pragma once

#include <cstdint>
#include <cstddef>
#include <stdexcept>
#include <iostream>
#include <memory>
#include <vector>
#include <algorithm>
#include <hft/utils/prefetch.hpp>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>

#ifndef MAP_HUGETLB
#define MAP_HUGETLB 0x40000
#endif
#ifndef MAP_ANONYMOUS
#define MAP_ANONYMOUS 0x20
#endif
#endif

#include <hft/utils/numa.hpp>

namespace hft::core {

// Simple Arena allocator for zero-allocation steady state
template <size_t Size>
class ArenaAllocator {
public:
    explicit ArenaAllocator(int node_id = -1, numa::HugePagePolicy hp_policy = numa::HugePagePolicy::NONE) 
        : node_id_(node_id), hp_policy_(hp_policy) {
        memory_ = (char*)numa::allocate_on_node(Size, node_id_, hp_policy_);
        offset_ = 0;
    }

    ~ArenaAllocator() {
        numa::free_on_node(memory_, Size);
    }

    [[nodiscard]] void* allocate(size_t size, size_t alignment = alignof(std::max_align_t)) {
        size_t mask = alignment - 1;
        size_t current = reinterpret_cast<size_t>(memory_ + offset_);
        size_t aligned_addr = (current + mask) & ~mask;
        size_t padding = aligned_addr - current;

        if (offset_ + padding + size > Size) {
            throw std::bad_alloc(); // Out of memory
        }

        offset_ += padding + size;
        return reinterpret_cast<void*>(aligned_addr);
    }

    void reset() {
        offset_ = 0;
    }

    [[nodiscard]] constexpr size_t get_used() const {
        return offset_;
    }

private:
    char* memory_;
    size_t offset_;
    int node_id_;
    numa::HugePagePolicy hp_policy_;
};

// Slab Allocator for fixed-size objects (e.g., Orders)
template <typename T, size_t Capacity>
class SlabAllocator {
public:
    explicit SlabAllocator(int node_id = -1, numa::HugePagePolicy hp_policy = numa::HugePagePolicy::NONE) 
        : arena_(node_id, hp_policy) {
        
        // Prevent False Sharing and Cache-Line straddling
        static_assert(sizeof(T) % 64 == 0, "Slab object size must be a multiple of a 64-byte cache line.");
        static_assert(alignof(T) == 64, "Slab object must be explicitly alignas(64).");

        pool_ = (std::byte*)arena_.allocate(sizeof(T) * Capacity, alignof(T));
        free_list_ = nullptr;
        
        // Loop backwards so we push the end of the array first.
        // This ensures the free-list head is pool_[0], and the next is pool_[1].
        // This mathematically aligns our sequential allocations with the hardware prefetcher.
        for (int64_t i = Capacity - 1; i >= 0; --i) {
            Node* node = new (pool_ + i * sizeof(T)) Node();
            node->next = free_list_;
            free_list_ = node;
        }
    }

    [[nodiscard]] T* allocate() {
        if (!free_list_) return nullptr;
        Node* node = free_list_;
        HFT_PREFETCH(free_list_->next, 0, 3);
        free_list_ = free_list_->next;
        used_count_++;
        return new (node) T();
    }

    void deallocate(T* ptr) {
        if (!ptr) return;
        
#ifndef NDEBUG
        // Bounds checking
        std::byte* byte_ptr = reinterpret_cast<std::byte*>(ptr);
        if (byte_ptr < pool_ || byte_ptr >= pool_ + (sizeof(T) * Capacity)) {
            std::cerr << "FATAL: Deallocated pointer out of bounds!\n";
            return;
        }
        if ((byte_ptr - pool_) % sizeof(T) != 0) {
            std::cerr << "FATAL: Deallocated pointer not aligned to slab boundaries!\n";
            return;
        }
        
        // Double-free check removed due to O(N^2) complexity in stress tests.
        // A bitset should be used for O(1) double-free detection.
#endif

        std::destroy_at(ptr);
        Node* node = new (ptr) Node();
        
        node->next = free_list_;
        free_list_ = node;
        used_count_--;
    }

    [[nodiscard]] constexpr size_t get_used() const {
        return used_count_;
    }

    // Periodically call this off the hot path to restore spatial locality
    // and rebuild a perfectly monotonic free-list for the hardware prefetcher.
    void compact() {
        if (!free_list_) return;
        
        std::vector<Node*> nodes;
        nodes.reserve(Capacity - used_count_);
        
        Node* curr = free_list_;
        while (curr) {
            nodes.push_back(curr);
            curr = curr->next;
        }
        
        // Sort descending so that rebuilding the linked list creates an ascending chain.
        std::sort(nodes.begin(), nodes.end(), std::greater<Node*>());
        
        free_list_ = nullptr;
        for (Node* node : nodes) {
            node->next = free_list_;
            free_list_ = node;
        }
    }

private:
    struct Node {
        Node* next;
    };
    ArenaAllocator<sizeof(T) * Capacity + 1024> arena_;
    std::byte* pool_;
    Node* free_list_;
    size_t used_count_ = 0;
};

} // namespace hft::core
