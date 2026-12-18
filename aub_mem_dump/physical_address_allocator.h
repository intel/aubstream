/*
 * Copyright (C) 2022-2026 Intel Corporation
 *
 * SPDX-License-Identifier: MIT
 *
 */

#pragma once
#include "alloc_tools.h"
#include "aubstream/shared_mem_info.h"
#include <algorithm>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <list>
#include <vector>

namespace aub_stream {
const size_t reservedGGTTSpace = 0x80000;

// Below 4 GiB, platforms use the range from 3 GiB for MMIO (device BARs) instead of
// system memory, so the GPU does not see system memory pages placed there.
constexpr uint64_t lowMmioRangeStart = 0xC0000000;
constexpr uint64_t lowMmioRangeEnd = 0x100000000;

template <typename AddressType>
struct SimpleAllocator {
    explicit SimpleAllocator(AddressType firstAddress)
        : nextAddress(firstAddress) {
    }

    SimpleAllocator(AddressType firstAddress, AddressType excludedRangeStart, AddressType excludedRangeEnd)
        : nextAddress(firstAddress), excludedRangeStart(excludedRangeStart), excludedRangeEnd(excludedRangeEnd) {
    }

    virtual AddressType alignedAlloc(size_t size, AddressType alignment) {
        std::lock_guard<std::mutex> guard(mutex);

        alignment = std::max(alignment, AddressType(4096u));
        auto freeAllocationIt = std::find_if(freeAllocationsMap.begin(), freeAllocationsMap.end(), [size, alignment](const std::pair<AddressType, size_t> &usedAllocation) {
            return usedAllocation.second == size && (usedAllocation.first & (alignment - 1)) == 0;
        });

        if (freeAllocationIt != freeAllocationsMap.end()) {
            auto physicalAddress = freeAllocationIt->first;
            usedAllocationsMap.insert(*freeAllocationIt);
            freeAllocationsMap.erase(freeAllocationIt);
            return physicalAddress;
        }

        alignNextAddress(alignment);
        if (nextAddress < excludedRangeEnd && nextAddress + AddressType(size) > excludedRangeStart) {
            nextAddress = excludedRangeEnd;
            alignNextAddress(alignment);
        }
        auto physicalAddress = nextAddress;
        nextAddress += AddressType(size);
        usedAllocationsMap.insert({physicalAddress, size});
        return physicalAddress;
    }

    virtual void alignedFree(uint64_t address) {
        std::lock_guard<std::mutex> guard(mutex);

        auto usedAllocationIt = usedAllocationsMap.find(static_cast<AddressType>(address));
        if (usedAllocationIt != usedAllocationsMap.end()) {
            freeAllocationsMap.insert(*usedAllocationIt);
            usedAllocationsMap.erase(usedAllocationIt);
        }
    }
    virtual ~SimpleAllocator() = default;

  protected:
    void alignNextAddress(AddressType alignment) {
        nextAddress += alignment - 1;
        nextAddress &= ~(alignment - 1);
    }

    std::mutex mutex;
    AddressType nextAddress;
    AddressType excludedRangeStart = 0;
    AddressType excludedRangeEnd = 0;

    std::multimap<AddressType, size_t> usedAllocationsMap;
    std::multimap<AddressType, size_t> freeAllocationsMap;
};

struct PhysicalAddressAllocator {
    virtual ~PhysicalAddressAllocator() = default;
    virtual uint64_t reservePhysicalMemory(uint32_t memoryBank, size_t size, size_t alignment) = 0;
    virtual void freePhysicalMemory(uint32_t memoryBank, uint64_t address) = 0;
    virtual bool isPhysicalMemoryReleaseSupported() const { return true; }

    static constexpr uint32_t mainBank = 0;
};

struct PhysicalAddressAllocatorSimple : public PhysicalAddressAllocator {
    PhysicalAddressAllocatorSimple() : mainAllocator(reservedGGTTSpace, lowMmioRangeStart, lowMmioRangeEnd) {
    }

    PhysicalAddressAllocatorSimple(uint32_t numberOfAllocators, uint64_t singleAllocatorSize, bool localMemorySupport);
    uint64_t reservePhysicalMemory(uint32_t memoryBank, size_t size, size_t alignment) override;
    void freePhysicalMemory(uint32_t memoryBank, uint64_t address) override;

  protected:
    SimpleAllocator<uint64_t> mainAllocator;
    uint32_t numberOfAllocators = 0;
    uint64_t allocatorSize = 0x80000000;
    std::vector<std::unique_ptr<SimpleAllocator<uint64_t>>> allocators;
};

struct PhysicalAddressAllocatorHeap : public PhysicalAddressAllocator {
    PhysicalAddressAllocatorHeap() {
    }
    uint64_t reservePhysicalMemory(uint32_t memoryBank, size_t size, size_t alignment) override;
    void freePhysicalMemory(uint32_t memoryBank, uint64_t address) override;
    bool isPhysicalMemoryReleaseSupported() const override { return false; }

  protected:
    std::list<std::unique_ptr<uint8_t, decltype(&aligned_free)>> storage;
};

struct PhysicalAddressAllocatorSimpleAndSHM4Mapper : public PhysicalAddressAllocatorSimple {
    PhysicalAddressAllocatorSimpleAndSHM4Mapper(uint32_t numberOfAllocators, uint64_t singleAllocatorSize, bool localMemorySupport, SharedMemoryInfo *smInfo);
    uint64_t reservePhysicalMemory(uint32_t memoryBank, size_t size, size_t alignment) override;

    virtual uint64_t reserveOnlyPhysicalSpace(uint32_t memoryBank, size_t size, size_t alignment);
    virtual void mapSystemMemoryToPhysicalAddress(uint64_t physAddress, size_t size, size_t alignment, bool isLocalMemory, const void *p);
    virtual void translatePhysicalAddressToSystemMemory(uint64_t physAddress, size_t size, bool isLocalMemory, void *&p, size_t &availableSize);
    void freePhysicalMemory(uint32_t memoryBank, uint64_t address) override;
    bool isPhysicalMemoryReleaseSupported() const override { return false; }

  protected:
    typedef uint8_t *TranslationTableElement;
    typedef const uint8_t *ConstTranslationTableElement;

    SharedMemoryInfo *sharedMemoryInfo = nullptr;
    std::list<std::unique_ptr<uint8_t, decltype(&aligned_free)>> storage;
};

} // namespace aub_stream
