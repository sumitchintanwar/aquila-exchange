#pragma once

#include <cstdint>
#include <iostream>
#include <cstddef>
#include <cassert>
#include <hft/utils/prefetch.hpp>
#include <hft/utils/snapshot_engine.hpp>
#include <hft/utils/allocator.hpp>
#include <vector>

namespace hft::core {

enum class Side : uint8_t {
    BUY = 0,
    SELL = 1
};

/**
 * @brief Represents a single resting order in the book.
 * 
 * DESIGN DECISION: alignas(64)
 * We align the struct to 64 bytes so that exactly one Order struct fits into a 
 * standard 64-byte L1 cache line on x86_64 architecture. This prevents false 
 * sharing and ensures optimal prefetching when iterating through the queue.
 * Previously this was 32 bytes, but 64-bit pointers bloated it to 40 bytes, 
 * causing cross-line splitting.
 * 
 * DESIGN DECISION: Intrusive Pointers (next/prev)
 * By embedding the pointers directly into the Order struct, we avoid wrapping 
 * the order in a separate Node struct (like list). This guarantees zero 
 * heap allocation during insertion and perfect cache locality if orders are 
 * allocated sequentially from a Slab pool.
 */
struct alignas(64) Order {
    uint64_t order_id;
    uint32_t client_id;
    uint32_t price_index; // The discrete tick index (e.g., $100.00 -> 10000)
    uint32_t quantity;
    Side     side;
    
    // Padding byte to align pointers
    uint8_t  _padding[3]; 

    Order* next{nullptr};
    Order* prev{nullptr};
};

/**
 * @brief Represents a single price level containing a FIFO queue of orders.
 * 
 * DESIGN DECISION: alignas(64)
 * We pad this struct to exactly 64 bytes. When we create an array of PriceLevels,
 * `PriceLevel levels[MAX_TICKS]`, each level will sit exactly on a single cache line.
 * When the matching engine linearly scans for the best bid/ask, the CPU prefetcher 
 * will seamlessly pull the next 64-byte block into L1 cache, avoiding cache misses.
 */
struct PriceLevel {
    Order* head{nullptr};
    Order* tail{nullptr};
};

struct PriceLevelStats {
    uint64_t total_volume{0};
    uint32_t order_count{0};
};

/**
 * @brief A contiguous chunk of 256 price levels.
 * 
 * 256 * 64 bytes = 16 KB for the levels array, plus 2 KB for the stats array.
 * Fits perfectly in L1 cache and minimizes DTLB thrashing.
 */
struct alignas(64) PriceLevelChunk {
    static constexpr size_t ChunkSize = 256;
    PriceLevel levels[ChunkSize];
    PriceLevelStats stats[ChunkSize];
};

/**
 * @brief One side of the order book (Bids or Asks).
 * 
 * DESIGN DECISION: Sparse Page Table (Chunks)
 * To avoid the 6.4 MB memory footprint of a flat array, we use a 2-level 
 * sparse array. The L1 directory (chunks_) stays tiny in the L1 cache.
 * Chunks are allocated on demand using a dedicated slab allocator.
 */
template <size_t MaxTicks, Side S>
class OrderBookSide {
public:
    static constexpr size_t ChunkSize = PriceLevelChunk::ChunkSize;
    static constexpr size_t NumChunks = (MaxTicks + ChunkSize - 1) / ChunkSize;

    OrderBookSide() 
        : best_price_index_(S == Side::BUY ? 0 : MaxTicks - 1) 
    {
        for (size_t i = 0; i < NumChunks; ++i) {
            chunks_[i] = nullptr;
        }
    }

    /**
     * @brief O(1) Insert
     * We look up the PriceLevel array directly using the index. 
     * We append to the tail of the intrusive doubly-linked list.
     */
    void insert(Order* order) {
        assert(order != nullptr);
        assert(order->price_index < MaxTicks);
        assert(order->quantity > 0);

        uint32_t px = order->price_index;
        size_t chunk_idx = px / ChunkSize;
        size_t local_idx = px % ChunkSize;

        if (!chunks_[chunk_idx]) [[unlikely]] {
            chunks_[chunk_idx] = chunk_allocator_.allocate();
            if (!chunks_[chunk_idx]) throw std::runtime_error("OOM allocating PriceLevelChunk");
        }
        
        PriceLevelChunk* chunk = chunks_[chunk_idx];
        PriceLevel& level = chunk->levels[local_idx];
        
        // Append to tail
        order->next = nullptr;
        order->prev = level.tail;

        if (level.tail) {
            level.tail->next = order;
        } else {
            // First order at this price level
            level.head = order;
        }
        level.tail = order;
        
        // Update aggregates
        chunk->stats[local_idx].total_volume += order->quantity;
        chunk->stats[local_idx].order_count++;

        // Update the best price index unconditionally to avoid branching where possible, 
        // though a branch here is highly predictable.
        if constexpr (S == Side::BUY) {
            if (px > best_price_index_) best_price_index_ = px;
        } else {
            if (px < best_price_index_) best_price_index_ = px;
        }
    }

    /**
     * @brief O(1) Cancel
     * Because we are given the physical Order pointer, we don't need to search 
     * for it. We instantly update the adjacent pointers to unlink it.
     */
    void cancel(Order* order) {
        assert(order != nullptr);
        uint32_t px = order->price_index;
        size_t chunk_idx = px / ChunkSize;
        size_t local_idx = px % ChunkSize;
        PriceLevelChunk* chunk = chunks_[chunk_idx];
        assert(chunk != nullptr); // Should not be null if we are canceling an order from it
        
        PriceLevel& level = chunk->levels[local_idx];

        // Unlink from previous
        if (order->prev) {
            order->prev->next = order->next;
        } else {
            level.head = order->next;
        }

        // Unlink from next
        if (order->next) {
            order->next->prev = order->prev;
        } else {
            level.tail = order->prev;
        }

        // Update aggregates
        chunk->stats[local_idx].total_volume -= order->quantity;
        chunk->stats[local_idx].order_count--;

        // If we just removed the very last order at the BEST price level, 
        // we must scan to find the next best price.
        if (level.head == nullptr && px == best_price_index_) {
            advance_best_price();
        }
    }

    /**
     * @brief Linear scan to find the next populated price level.
     * While technically O(K) where K is the spread size, because the array is 
     * perfectly contiguous and cache-aligned, this scan executes entirely in L1 
     * cache at nanosecond speeds.
     */
    /**
     * @brief Aggressive matching logic (sweeps resting orders)
     * Demonstrates Software Prefetching for linked list traversal.
     */
    uint32_t match(uint32_t aggressive_qty, uint32_t limit_price) {
        uint32_t remaining_qty = aggressive_qty;
        
        // Loop while we still have qty to fill and haven't crossed the spread
        while (remaining_qty > 0) {
            size_t chunk_idx = best_price_index_ / ChunkSize;
            size_t local_idx = best_price_index_ % ChunkSize;
            PriceLevelChunk* chunk = chunks_[chunk_idx];
            
            // Check if limit price is crossed (simplistic for demo)
            if constexpr (S == Side::BUY) {
                // If we are matching against the Bid book, we are selling.
                // We stop if the best bid is lower than our minimum acceptable sell price.
                if (best_price_index_ < limit_price) [[unlikely]] break;
            } else {
                // If we are matching against the Ask book, we are buying.
                // We stop if the best ask is higher than our maximum acceptable buy price.
                if (best_price_index_ > limit_price) [[unlikely]] break;
            }

            if (!chunk || chunk->levels[local_idx].head == nullptr) [[unlikely]] {
                // Should not happen unless book is empty
                break;
            }

            PriceLevel& best_level = chunk->levels[local_idx];
            Order* current = best_level.head;

            while (current != nullptr && remaining_qty > 0) {
                // [SOFTWARE PREFETCH]
                // Linked lists completely blind the CPU hardware prefetcher.
                // We manually tell the memory controller to pull the NEXT order into L1 cache 
                // immediately, so it arrives exactly when the loop advances.
                // (rw=1 for write intent, locality=3 to keep in L1 cache)
                HFT_PREFETCH(current->next, 1, 3);

                uint32_t trade_qty = std::min(remaining_qty, current->quantity);
                remaining_qty -= trade_qty;
                current->quantity -= trade_qty;
                
                chunk->stats[local_idx].total_volume -= trade_qty;

                Order* next_order = current->next; // Guaranteed to hit L1 due to prefetch

                if (current->quantity == 0) [[likely]] {
                    // Fully filled, remove from book
                    cancel(current);
                }

                current = next_order;
            }

            // If we wiped out the price level, the cancel() logic already advanced the best price.
            // If the book is completely empty, best_level.head will be nullptr on next iter.
        }

        return aggressive_qty - remaining_qty; // return total filled qty
    }

    void advance_best_price() {
        if constexpr (S == Side::BUY) {
            while (best_price_index_ > 0) {
                size_t chunk_idx = best_price_index_ / ChunkSize;
                size_t local_idx = best_price_index_ % ChunkSize;
                if (chunks_[chunk_idx] && chunks_[chunk_idx]->levels[local_idx].head != nullptr) {
                    break;
                }
                best_price_index_--;
            }
        } else {
            while (best_price_index_ < MaxTicks - 1) {
                size_t chunk_idx = best_price_index_ / ChunkSize;
                size_t local_idx = best_price_index_ % ChunkSize;
                if (chunks_[chunk_idx] && chunks_[chunk_idx]->levels[local_idx].head != nullptr) {
                    break;
                }
                best_price_index_++;
            }
        }
    }

    // For test harnesses that manually match orders
    void reduce_level_volume(uint32_t price_index, uint32_t qty) {
        size_t chunk_idx = price_index / ChunkSize;
        size_t local_idx = price_index % ChunkSize;
        if (chunks_[chunk_idx]) {
            chunks_[chunk_idx]->stats[local_idx].total_volume -= qty;
        }
    }

    // O(1) Accessors
    PriceLevel& get_level(uint32_t price_index) {
        size_t chunk_idx = price_index / ChunkSize;
        size_t local_idx = price_index % ChunkSize;
        if (!chunks_[chunk_idx]) [[unlikely]] {
            chunks_[chunk_idx] = chunk_allocator_.allocate();
            if (!chunks_[chunk_idx]) throw std::runtime_error("OOM allocating PriceLevelChunk");
        }
        return chunks_[chunk_idx]->levels[local_idx];
    }
    
    const PriceLevel& get_level(uint32_t price_index) const {
        size_t chunk_idx = price_index / ChunkSize;
        size_t local_idx = price_index % ChunkSize;
        if (!chunks_[chunk_idx]) {
            static const PriceLevel empty_level{};
            return empty_level;
        }
        return chunks_[chunk_idx]->levels[local_idx];
    }
    
    PriceLevelStats get_level_stats(uint32_t price_index) const {
        size_t chunk_idx = price_index / ChunkSize;
        size_t local_idx = price_index % ChunkSize;
        if (!chunks_[chunk_idx]) {
            return PriceLevelStats{};
        }
        return chunks_[chunk_idx]->stats[local_idx];
    }
    
    uint32_t get_best_price() const { return best_price_index_; }
    PriceLevel& get_best_level() { return get_level(best_price_index_); }
    PriceLevelStats get_best_level_stats() const { return get_level_stats(best_price_index_); }

    std::vector<LogicalOrder> extract_logical_snapshot() const {
        std::vector<LogicalOrder> logical_orders;
        for (uint32_t px = 0; px < MaxTicks; ++px) {
            size_t chunk_idx = px / ChunkSize;
            size_t local_idx = px % ChunkSize;
            if (!chunks_[chunk_idx]) continue;
            
            Order* current = chunks_[chunk_idx]->levels[local_idx].head;
            while (current) {
                LogicalOrder lo;
                lo.order_id = current->order_id;
                lo.client_id = current->client_id;
                lo.price_index = current->price_index;
                lo.quantity = current->quantity;
                lo.side = static_cast<uint8_t>(current->side);
                logical_orders.push_back(lo);
                current = current->next;
            }
        }
        return logical_orders;
    }

    template <size_t N>
    void rebuild_from_logical_snapshot(const std::vector<LogicalOrder>& logical_orders, SlabAllocator<Order, N>& allocator) {
        // First, reset the state and deallocate existing orders to prevent memory leaks
        best_price_index_ = (S == Side::BUY ? 0 : MaxTicks - 1);
        for (size_t c = 0; c < NumChunks; ++c) {
            if (chunks_[c]) {
                for (size_t local_idx = 0; local_idx < ChunkSize; ++local_idx) {
                    Order* current = chunks_[c]->levels[local_idx].head;
                    while (current) {
                        Order* next = current->next;
                        allocator.deallocate(current);
                        current = next;
                    }
                    chunks_[c]->levels[local_idx].head = nullptr;
                    chunks_[c]->levels[local_idx].tail = nullptr;
                    chunks_[c]->stats[local_idx].total_volume = 0;
                    chunks_[c]->stats[local_idx].order_count = 0;
                }
                // Optional: Deallocate chunks entirely here, or just reuse them.
            }
        }

        // Now, re-insert every order
        for (const auto& lo : logical_orders) {
            if (static_cast<Side>(lo.side) == S) {
                Order* order = allocator.allocate();
                if (!order) {
                    throw std::runtime_error("Allocator out of memory during snapshot hydration");
                }
                order->order_id = lo.order_id;
                order->client_id = lo.client_id;
                order->price_index = lo.price_index;
                order->quantity = lo.quantity;
                order->side = S;
                insert(order);
            }
        }
    }

private:
    uint32_t best_price_index_;
    PriceLevelChunk* chunks_[NumChunks];
    SlabAllocator<PriceLevelChunk, NumChunks> chunk_allocator_;
};

} // namespace hft::core
