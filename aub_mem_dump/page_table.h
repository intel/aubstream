/*
 * Copyright (C) 2022-2026 Intel Corporation
 *
 * SPDX-License-Identifier: MIT
 *
 */

#pragma once
#include "physical_address_allocator.h"
#include "page_table_entry_bits.h"
#include "aubstream/allocation_params.h"

#include <cassert>
#include <cstdint>
#include <map>
#include <memory>
#include <vector>
#include <mutex>
namespace aub_stream {

struct SharedPhysicalBlock {
    SharedPhysicalBlock(PhysicalAddressAllocator *allocator, uint32_t memoryBank, uint64_t physicalAddress)
        : allocator(allocator), memoryBank(memoryBank), physicalAddress(physicalAddress) {}
    ~SharedPhysicalBlock() {
        if (allocator) { // null for caller-provided memory
            allocator->freePhysicalMemory(memoryBank, physicalAddress);
        }
    }
    SharedPhysicalBlock(const SharedPhysicalBlock &) = delete;
    SharedPhysicalBlock &operator=(const SharedPhysicalBlock &) = delete;

    PhysicalAddressAllocator *allocator;
    const uint32_t memoryBank;
    const uint64_t physicalAddress;
    bool reservationPending = true;
};

namespace Ps64 {
constexpr size_t pageSize = 4096u;
constexpr uint32_t groupEntries = 16u;
constexpr size_t groupSize = groupEntries * pageSize;
} // namespace Ps64

namespace PageTableLevel {
constexpr int Pte = 0;
constexpr int Pde = 1;
constexpr int Pdp = 2;
constexpr int Pml4 = 3;
constexpr int Pml5 = 4;
} // namespace PageTableLevel

struct Gpu;

struct PageTable {

    PageTable(const Gpu &gpu, PhysicalAddressAllocator *physicalAddressAllocator, size_t size, unsigned int tableCount, uint32_t memoryBank);

    PageTable(const Gpu &gpu, uint64_t physicalAddress, uint32_t memoryBank)
        : PageTable(gpu, nullptr, 0, 0, memoryBank) {
        this->physicalAddress = physicalAddress;
    }

    PageTable(const Gpu &gpu, uint64_t physicalAddress, uint32_t memoryBank, const AllocationParams::AdditionalParams &additionalAllocParams)
        : PageTable(gpu, physicalAddress, memoryBank) {
        this->additionalAllocParams = additionalAllocParams;
    }

    PageTable(const Gpu &gpu, PhysicalAddressAllocator *physicalAddressAllocator, size_t size, unsigned int tableCount, uint32_t memoryBank, const AllocationParams::AdditionalParams &additionalAllocParams)
        : PageTable(gpu, physicalAddressAllocator, size, tableCount, memoryBank) {
        this->additionalAllocParams = additionalAllocParams;
    }

    virtual ~PageTable();

    virtual unsigned int getIndex(uint64_t gfxAddress) {
        return 0;
    }

    virtual PageTable *allocateChild(const Gpu &gpu, size_t pageSize, uint32_t pageTableMemoryBank) {
        return nullptr;
    }

    virtual PageTable *allocateChild(const Gpu &gpu, size_t pageSize, uint32_t pageTableMemoryBank, const AllocationParams::AdditionalParams &additionalAllocParams) {
        return nullptr;
    }

    virtual PageTable *allocateChild(const Gpu &gpu, size_t pageSize, uint32_t pageTableMemoryBank, const AllocationParams::AdditionalParams &additionalAllocParams, uint64_t physicalAddress) {
        return nullptr;
    }

    PageTable *getChild(unsigned int index) {
        if (table.size() <= index) {
            return nullptr;
        }
        return table[index];
    }

    void setChild(unsigned int index, PageTable *child) {
        if (table.size() <= index) {
            table.resize(index + 1);
        }
        table[index] = child;
    }

    bool isLocalMemory() const {
        return memoryBank != 0;
    }

    virtual uint64_t getEntryValue() const;

    uint64_t getPhysicalAddress() const {
        return physicalAddress;
    }

    void setPhysicalAddress(uint64_t physicalAddressIn) {
        assert(numLevels == 0 && "physical address of a page table root must not change");
        physicalAddress = physicalAddressIn;
    }

    PhysicalAddressAllocator *getPhysicalAddressAllocator() {
        return allocator;
    }

    uint32_t getMemoryBank() const {
        return memoryBank;
    }

    void setMemoryBank(uint32_t memoryBankIn) {
        memoryBank = memoryBankIn;
    }

    uint32_t getNumAddressBits() const {
        return numAddressBits;
    }

    uint32_t getNumLevels() const {
        return numLevels;
    }

    const Gpu &getGpu() const {
        return gpu;
    }

    const AllocationParams::AdditionalParams &peekAllocationParams() const {
        return additionalAllocParams;
    }

    bool isEmpty() const {
        for (const auto &entry : table) {
            if (entry != nullptr) {
                return false;
            }
        }
        return true;
    }

    // Returns page size for leaf nodes (PTE, Page2MB), 0 for non-leaf nodes
    virtual size_t getPageSize() const {
        return 0;
    }

    void setPs64(bool enable) { ps64 = enable; }
    bool isPs64() const { return ps64; }

    void setSharedPhysicalBlock(std::shared_ptr<SharedPhysicalBlock> block) { sharedPhysicalBlock = std::move(block); }
    const std::shared_ptr<SharedPhysicalBlock> &getSharedPhysicalBlock() const { return sharedPhysicalBlock; }

    void releaseOwnedPhysicalMemory() {
        assert(table.empty() && "only leaf entries own physical memory");
        if (allocator) {
            allocator->freePhysicalMemory(memoryBank, physicalAddress);
            allocator = nullptr;
        }
    }

    void detachPhysicalMemory() {
        assert(table.empty() && "only leaf entries own physical memory");
        allocator = nullptr;
        if (sharedPhysicalBlock) {
            sharedPhysicalBlock->allocator = nullptr;
        }
    }

    void setPendingWrite(bool enable) { pendingWrite = enable; }
    bool isPendingWrite() const { return pendingWrite; }

  protected:
    const Gpu &gpu;
    PhysicalAddressAllocator *allocator;
    AllocationParams::AdditionalParams additionalAllocParams = {};
    uint64_t physicalAddress;
    uint32_t memoryBank = 0;
    std::vector<PageTable *> table;
    bool ps64 = false;
    bool pendingWrite = false;
    std::shared_ptr<SharedPhysicalBlock> sharedPhysicalBlock;

    // Only defined for PML5/PML4/PDP4/GGTT
    uint32_t numAddressBits = 0;
    uint32_t numLevels = 0;
};

using PageTableMemory = PageTable;

template <typename PageTableMemoryType>
struct PTEBase : public PageTable {
    PageTable *allocateChild(const Gpu &gpu, size_t pageSize, uint32_t pageTableMemoryBank) override {
        return new PageTableMemoryType(gpu, allocator, pageSize, 0u, pageTableMemoryBank);
    }

    PageTable *allocateChild(const Gpu &gpu, size_t pageSize, uint32_t pageTableMemoryBank, const AllocationParams::AdditionalParams &additionalAllocParams) override {
        return new PageTableMemoryType(gpu, allocator, pageSize, 0u, pageTableMemoryBank, additionalAllocParams);
    }

    // Allocate child at pre-reserved physical address
    PageTable *allocateChild(const Gpu &gpu, size_t pageSize, uint32_t pageTableMemoryBank, const AllocationParams::AdditionalParams &additionalAllocParams, uint64_t physicalAddress) override {
        return new PageTableMemoryType(gpu, physicalAddress, pageTableMemoryBank, additionalAllocParams);
    }

    PTEBase(const Gpu &gpu, PhysicalAddressAllocator *physicalAddressAllocator, uint32_t memoryBank)
        : PageTable(gpu, physicalAddressAllocator, 4096u, 512u, memoryBank) {
    }

    PTEBase(const Gpu &gpu, uint64_t physicalAddress, uint32_t memoryBank)
        : PageTable(gpu, physicalAddress, memoryBank) {
    }

    size_t getPageSize() const override = 0;
};

using PTE = PTEBase<PageTableMemory>;

struct LegacyPTE64KB : public PTE {
    LegacyPTE64KB(const Gpu &gpu, PhysicalAddressAllocator *physicalAddressAllocator, uint32_t memoryBank)
        : PTE(gpu, physicalAddressAllocator, memoryBank) {
    }

    LegacyPTE64KB(const Gpu &gpu, uint64_t physicalAddress, uint32_t memoryBank)
        : PTE(gpu, physicalAddress, memoryBank) {
    }

    uint64_t getEntryValue() const override {
        return getPhysicalAddress() | toBitValue(PpgttEntryBits::legacyIntermediatePageSizeBit, PpgttEntryBits::writableBit, PpgttEntryBits::presentBit);
    }

    unsigned int getIndex(uint64_t gfxAddress) override {
        return (gfxAddress >> 12) & 0x1f0;
    }

    size_t getPageSize() const override {
        return 65536u;
    }
};

struct PTE64KB : public PTE {
    PTE64KB(const Gpu &gpu, PhysicalAddressAllocator *physicalAddressAllocator, uint32_t memoryBank)
        : PTE(gpu, physicalAddressAllocator, memoryBank) {
    }

    PTE64KB(const Gpu &gpu, uint64_t physicalAddress, uint32_t memoryBank)
        : PTE(gpu, physicalAddress, memoryBank) {
    }

    uint64_t getEntryValue() const override {
        return getPhysicalAddress() | toBitValue(PpgttEntryBits::intermediatePageSizeBit, PpgttEntryBits::writableBit, PpgttEntryBits::presentBit);
    }

    unsigned int getIndex(uint64_t gfxAddress) override {
        return (gfxAddress >> 16) & 0x1f;
    }

    size_t getPageSize() const override {
        return 65536u;
    }
};

struct PTE4KB : public PTE {
    PTE4KB(const Gpu &gpu, PhysicalAddressAllocator *physicalAddressAllocator, uint32_t memoryBank)
        : PTE(gpu, physicalAddressAllocator, memoryBank) {
    }

    PTE4KB(const Gpu &gpu, uint64_t physicalAddress, uint32_t memoryBank)
        : PTE(gpu, physicalAddress, memoryBank) {
    }

    uint64_t getEntryValue() const override {
        return getPhysicalAddress() | toBitValue(PpgttEntryBits::writableBit, PpgttEntryBits::presentBit);
    }

    unsigned int getIndex(uint64_t gfxAddress) override {
        return (gfxAddress >> 12) & 0x1ff;
    }

    size_t getPageSize() const override {
        return 4096u;
    }
};

struct Page2MB : public PageTable {
    static constexpr size_t pageSize2MB = 2 * 1024 * 1024;

    Page2MB(const Gpu &gpu, PhysicalAddressAllocator *physicalAddressAllocator, uint32_t memoryBank)
        : PageTable(gpu, physicalAddressAllocator, pageSize2MB, 0u, memoryBank) {
    }

    Page2MB(const Gpu &gpu, uint64_t physicalAddress, uint32_t memoryBank)
        : PageTable(gpu, physicalAddress, memoryBank) {
        assert((physicalAddress & (pageSize2MB - 1)) == 0 && "Page2MB physical address must be 2MB aligned");
    }

    Page2MB(const Gpu &gpu, uint64_t physicalAddress, uint32_t memoryBank, const AllocationParams::AdditionalParams &additionalAllocParams)
        : PageTable(gpu, physicalAddress, memoryBank, additionalAllocParams) {
        assert((physicalAddress & (pageSize2MB - 1)) == 0 && "Page2MB physical address must be 2MB aligned");
    }

    Page2MB(const Gpu &gpu, PhysicalAddressAllocator *physicalAddressAllocator, uint32_t memoryBank, const AllocationParams::AdditionalParams &additionalAllocParams)
        : PageTable(gpu, physicalAddressAllocator, pageSize2MB, 0u, memoryBank, additionalAllocParams) {
    }

    uint64_t getEntryValue() const override;

    size_t getPageSize() const override {
        return pageSize2MB;
    }
};

template <typename ChildType4KB, typename ChildType64KB>
struct PDEBase : public PageTable {
    uint64_t getEntryValue() const override {
        return getPhysicalAddress() | toBitValue(PpgttEntryBits::writableBit, PpgttEntryBits::presentBit);
    }

    unsigned int getIndex(uint64_t gfxAddress) override {
        return (gfxAddress >> 21) & 0x1ff;
    }

    PageTable *allocateChild(const Gpu &gpu, size_t pageSize, uint32_t pageTableMemoryBank) override {
        if (pageSize == Page2MB::pageSize2MB) {
            // Page2MB is a leaf node - can have different memory bank than parent PDE
            return new Page2MB(gpu, allocator, pageTableMemoryBank);
        }
        assert(pageTableMemoryBank == memoryBank);
        if (pageSize == 65536u) {
            return new ChildType64KB(gpu, allocator, pageTableMemoryBank);
        } else {
            return new ChildType4KB(gpu, allocator, pageTableMemoryBank);
        }
    }

    PageTable *allocateChild(const Gpu &gpu, size_t pageSize, uint32_t pageTableMemoryBank, const AllocationParams::AdditionalParams &additionalAllocParams) override {
        if (pageSize == Page2MB::pageSize2MB) {
            // Page2MB is a leaf node - can have different memory bank than parent PDE
            return new Page2MB(gpu, allocator, pageTableMemoryBank, additionalAllocParams);
        }
        assert(pageTableMemoryBank == memoryBank);
        return allocateChild(gpu, pageSize, pageTableMemoryBank);
    }

    PageTable *allocateChild(const Gpu &gpu, size_t pageSize, uint32_t pageTableMemoryBank, const AllocationParams::AdditionalParams &additionalAllocParams, uint64_t physicalAddress) override {
        if (pageSize == Page2MB::pageSize2MB) {
            // Page2MB is a leaf node - can have different memory bank than parent PDE
            return new Page2MB(gpu, physicalAddress, pageTableMemoryBank, additionalAllocParams);
        }
        assert(pageTableMemoryBank == memoryBank);
        return allocateChild(gpu, pageSize, pageTableMemoryBank);
    }

    PDEBase(const Gpu &gpu, PhysicalAddressAllocator *physicalAddressAllocator, uint32_t memoryBank)
        : PageTable(gpu, physicalAddressAllocator, 4096u, 512u, memoryBank) {
    }
};

using PDE = PDEBase<PTE4KB, PTE64KB>;
using LegacyPDE = PDEBase<PTE4KB, LegacyPTE64KB>;

template <typename ChildType>
struct PDPBase : public PageTable {
    uint64_t getEntryValue() const override {
        return getPhysicalAddress() | toBitValue(PpgttEntryBits::writableBit, PpgttEntryBits::presentBit);
    }

    unsigned int getIndex(uint64_t gfxAddress) override {
        return (gfxAddress >> 30) & 0x1ff;
    }

    PageTable *allocateChild(const Gpu &gpu, size_t pageSize, uint32_t pageTableMemoryBank) override {
        assert(pageTableMemoryBank == memoryBank);
        return new ChildType(gpu, allocator, pageTableMemoryBank);
    }

    PDPBase(const Gpu &gpu, PhysicalAddressAllocator *physicalAddressAllocator, uint32_t memoryBank)
        : PageTable(gpu, physicalAddressAllocator, 4096u, 512u, memoryBank) {
    }
};

using PDP = PDPBase<PDE>;
using LegacyPDP = PDPBase<LegacyPDE>;

template <typename ChildType>
struct PML4Base : public PageTable {
    using AddressType = uint64_t;

    uint64_t getEntryValue() const override {
        return getPhysicalAddress() | toBitValue(PpgttEntryBits::writableBit, PpgttEntryBits::presentBit);
    }

    unsigned int getIndex(uint64_t gfxAddress) override {
        return (gfxAddress >> 39) & 0x1ff;
    }

    PageTable *allocateChild(const Gpu &gpu, size_t pageSize, uint32_t pageTableMemoryBank) override {
        assert(pageTableMemoryBank == memoryBank);
        return new ChildType(gpu, allocator, pageTableMemoryBank);
    }

    PML4Base(const Gpu &gpu, PhysicalAddressAllocator *physicalAddressAllocator, uint32_t memoryBank)
        : PageTable(gpu, physicalAddressAllocator, 4096u, 512u, memoryBank) {
        numAddressBits = 48;
        numLevels = 4;
    }
};

using PML4 = PML4Base<PDP>;
using LegacyPML4 = PML4Base<LegacyPDP>;

template <typename ChildType>
struct PDP4Base : public PageTable {
    using AddressType = uint32_t;

    uint64_t getEntryValue() const override {
        return getPhysicalAddress() | toBitValue(PpgttEntryBits::writableBit, PpgttEntryBits::presentBit);
    }

    unsigned int getIndex(uint64_t gfxAddress) override {
        return (gfxAddress >> 30) & 0x3;
    }

    PageTable *allocateChild(const Gpu &gpu, size_t pageSize, uint32_t pageTableMemoryBank) override {
        assert(pageTableMemoryBank == memoryBank);
        return new ChildType(gpu, allocator, pageTableMemoryBank);
    }

    PDP4Base(const Gpu &gpu, PhysicalAddressAllocator *physicalAddressAllocator, uint32_t memoryBank)
        : PageTable(gpu, physicalAddressAllocator, 0u, 4u, memoryBank) {
        numAddressBits = 32;
        numLevels = 3;
        PageTable::setChild(0, PDP4Base::allocateChild(gpu, 4096, memoryBank));
        PageTable::setChild(1, PDP4Base::allocateChild(gpu, 4096, memoryBank));
        PageTable::setChild(2, PDP4Base::allocateChild(gpu, 4096, memoryBank));
        PageTable::setChild(3, PDP4Base::allocateChild(gpu, 4096, memoryBank));
    }
};

using PDP4 = PDP4Base<PDE>;
using LegacyPDP4 = PDP4Base<LegacyPDE>;

struct GGTT : public PageTable {
    using AddressType = uint32_t;

    GGTT(const Gpu &gpu, PhysicalAddressAllocator *physicalAddressAllocator, uint32_t memoryBank, uint64_t gttBaseAddress = 0);

    unsigned int getIndex(uint64_t gfxAddress) override {
        return uint32_t(gfxAddress) >> 12;
    }

    PageTable *allocateChild(const Gpu &gpu, size_t pageSize, uint32_t pageTableMemoryBank) override {
        assert(pageTableMemoryBank == memoryBank);
        return new PageTableMemory(gpu, allocator, pageSize, 0u, pageTableMemoryBank);
    }

    size_t getPageSize() const override {
        return 4096u;
    }

    uint64_t entryOffset;

    auto getEntryOffset() const -> decltype(entryOffset) {
        return entryOffset;
    }

    std::unique_lock<std::mutex> obtainUniqueLock() {
        return std::unique_lock<std::mutex>(mutex);
    }

    SimpleAllocator<uint32_t> gfxAddressAllocator;
    // mmioEngine -> GGTT address of the engine's global HWSP, shared by all its contexts
    std::map<uint32_t, uint32_t> globalHWSPs;
    uint64_t gttTableOffset; // An offset into either System Memory or Local Memory base
    std::mutex mutex;
};

} // namespace aub_stream
