#pragma once

#include <cstdint>
#include <cstddef>
#include <stdexcept>
#include <iostream>

#ifdef _WIN32
#include <windows.h>
#else
#include <numaif.h>
#include <sys/mman.h>
#include <pthread.h>
#include <sched.h>
#endif

namespace hft::core::numa {

#ifdef TRANSPARENT
#undef TRANSPARENT
#endif

enum class HugePagePolicy {
    NONE,
    TRANSPARENT,
    EXPLICIT_2MB,
    EXPLICIT_1GB
};

/**
 * @brief Binds the current thread to a specific logical core.
 * 
 * On Windows, we find the processor mask for the given core and set the thread affinity.
 * On Linux, we use pthread_setaffinity_np with the CPU set for the core.
 */
inline void bind_thread_to_core(int core_id) {
    if (core_id < 0) return;

#ifdef _WIN32
    HANDLE thread_handle = GetCurrentThread();
    GROUP_AFFINITY group_affinity = {0};
    // Core ID to group/mask. Assuming up to 64 logical processors in group 0 for simplicity.
    group_affinity.Group = 0;
    group_affinity.Mask = (1ULL << core_id);
    if (!SetThreadGroupAffinity(thread_handle, &group_affinity, NULL)) {
        std::cerr << "[WARNING] Failed to bind thread to Core " << core_id << " on Windows. Error: " << GetLastError() << "\n";
    }
#else
    cpu_set_t cpuset;
    CPU_ZERO(&cpuset);
    CPU_SET(core_id, &cpuset);
    if (pthread_setaffinity_np(pthread_self(), sizeof(cpu_set_t), &cpuset) != 0) {
        std::cerr << "[WARNING] Failed to bind thread to Core " << core_id << " on Linux.\n";
    }
#endif
}

/**
 * @brief Allocates memory explicitly bound to a NUMA node with configurable Huge Page support.
 * Bypasses the OS "First Touch" policy.
 */
inline void* allocate_on_node(size_t size, int node_id, HugePagePolicy hp_policy = HugePagePolicy::NONE) {
#ifdef _WIN32
    void* ptr = nullptr;
    DWORD alloc_type = MEM_COMMIT | MEM_RESERVE;
    
    // Windows Huge Pages require SeLockMemoryPrivilege which is complex for a benchmark,
    // but the API mapping is provided below.
    if (hp_policy != HugePagePolicy::NONE && hp_policy != HugePagePolicy::TRANSPARENT) {
        alloc_type |= MEM_LARGE_PAGES;
    }

    if (node_id >= 0) {
        ptr = VirtualAllocExNuma(GetCurrentProcess(), NULL, size, 
                                 alloc_type, PAGE_READWRITE, 
                                 static_cast<DWORD>(node_id));
    }
    
    // Fallback if NUMA alloc fails or node_id < 0
    if (!ptr) {
        ptr = VirtualAlloc(NULL, size, alloc_type, PAGE_READWRITE);
    }
    
    if (!ptr) throw std::bad_alloc();
    return ptr;
#else
    int flags = MAP_PRIVATE | MAP_ANONYMOUS;
    
    if (hp_policy == HugePagePolicy::EXPLICIT_2MB) {
        flags |= MAP_HUGETLB | (21 << 26); // MAP_HUGE_SHIFT is 26
    } else if (hp_policy == HugePagePolicy::EXPLICIT_1GB) {
        flags |= MAP_HUGETLB | (30 << 26);
    }

    void* ptr = mmap(NULL, size, PROT_READ | PROT_WRITE, flags, -1, 0);
    if (ptr == MAP_FAILED) {
        if (hp_policy != HugePagePolicy::NONE) {
            std::cerr << "[WARNING] Explicit Huge Page allocation failed. Falling back to 4KB pages.\n";
            flags = MAP_PRIVATE | MAP_ANONYMOUS;
            ptr = mmap(NULL, size, PROT_READ | PROT_WRITE, flags, -1, 0);
        }
        if (ptr == MAP_FAILED) throw std::bad_alloc();
    }
    
    // THP Madvise Integration
    if (hp_policy == HugePagePolicy::TRANSPARENT) {
        madvise(ptr, size, MADV_HUGEPAGE);
    }
    
    if (node_id >= 0) {
        // Use mbind to strictly bind the memory to the specific node
        unsigned long nodemask = (1UL << node_id);
        if (mbind(ptr, size, MPOL_BIND, &nodemask, sizeof(nodemask) * 8 + 1, 0) != 0) {
            std::cerr << "[WARNING] mbind failed. Memory is not NUMA bound.\n";
        }
    }
    return ptr;
#endif
}

/**
 * @brief Frees NUMA-bound memory.
 */
inline void free_on_node(void* ptr, size_t size) {
    if (!ptr) return;
#ifdef _WIN32
    VirtualFree(ptr, 0, MEM_RELEASE);
#else
    munmap(ptr, size);
#endif
}

} // namespace hft::core::numa
