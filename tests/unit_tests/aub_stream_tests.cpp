/*
 * Copyright (C) 2022-2026 Intel Corporation
 *
 * SPDX-License-Identifier: MIT
 *
 */

#include "aub_mem_dump/memory_banks.h"
#include "aub_mem_dump/page_table.h"
#include "aub_mem_dump/page_table_entry_bits.h"
#include "aub_mem_dump/page_table_pml5.h"
#include "aub_mem_dump/aub_tbx_stream.h"
#include "aub_mem_dump/aub_shm_stream.h"
#include "aub_mem_dump/settings.h"
#include "aubstream/allocation_params.h"
#include "mock_aub_stream.h"
#include "test_defaults.h"
#include "tests/unit_tests/page_table_helper.h"
#include "gtest/gtest.h"
#include "tests/variable_backup.h"
#include "aubstream/hint_values.h"

#include "test.h"

using namespace aub_stream;
using ::testing::_;
namespace mock_os_calls {
extern std::unordered_map<std::string, std::string> environmentStrings;
}

// Walk the page table using only what was written to the stream.
// Returns true when every level down to the leaf has a stream entry matching the current node state.
static bool isFullyStreamed(PageTable &root, uint64_t va, const std::unordered_map<uint64_t, uint64_t> &streamedEntries) {
    PageTable *node = &root;
    for (uint32_t i = 0; i < root.getNumLevels(); ++i) {
        auto idx = node->getIndex(va);
        auto *child = node->getChild(idx);
        if (!child)
            return false;
        auto it = streamedEntries.find(node->getPhysicalAddress() + idx * sizeof(uint64_t));
        if (it == streamedEntries.end() || it->second != child->getEntryValue())
            return false;
        // Stop at a 2MB data leaf (no sub-entries) or at the final page-table level (PTE->data)
        if (child->getPageSize() == Page2MB::pageSize2MB || i == root.getNumLevels() - 1)
            return true;
        node = child;
    }
    return false;
}

struct AubStreamTest : public MockAubStreamFixture, public ::testing::Test {
    void SetUp() override {
        MockAubStreamFixture::SetUp();
        ON_CALL(stream, writeDiscontiguousPages(_, _, _))
            .WillByDefault(::testing::Invoke([this](const std::vector<PageEntryInfo> &entries, int, int) {
                for (auto &e : entries)
                    streamedEntries[e.physicalAddress] = e.tableEntry;
            }));
    }

    void TearDown() override {
        MockAubStreamFixture::TearDown();
    }

    std::unordered_map<uint64_t, uint64_t> streamedEntries;
};

TEST_F(AubStreamTest, multipleWriteMemoryShouldKeepSamePhysicalAddress) {
    uint8_t bytes[] = {'O', 'C', 'L', 0, 'N', 'E', 'O'};
    auto gfxAddress = 0xbadddadcu;

    PhysicalAddressAllocatorSimple allocator;
    PML4 ppgtt1(*gpu, &allocator, defaultMemoryBank);

    stream.writeMemory(&ppgtt1, {gfxAddress, bytes, sizeof(bytes), defaultMemoryBank, DataTypeHintValues::TraceNotype, 65536});

    EXPECT_NE(0u, ppgtt1.getPhysicalAddress());

    auto pdpe1 = ppgtt1.getChild(ppgtt1.getIndex(gfxAddress));
    EXPECT_NE(0u, pdpe1->getPhysicalAddress());

    auto pde1 = pdpe1->getChild(pdpe1->getIndex(gfxAddress));
    EXPECT_NE(0u, pde1->getPhysicalAddress());

    auto pte1 = pde1->getChild(pde1->getIndex(gfxAddress));
    EXPECT_NE(0u, pte1->getPhysicalAddress());

    auto page1 = pte1->getChild(pte1->getIndex(gfxAddress));
    EXPECT_NE(0u, page1->getPhysicalAddress());

    stream.writeMemory(&ppgtt1, {gfxAddress, bytes, sizeof(bytes), defaultMemoryBank, DataTypeHintValues::TraceNotype, 65536});
    auto pdpe2 = ppgtt1.getChild(ppgtt1.getIndex(gfxAddress));
    EXPECT_EQ(pdpe1->getPhysicalAddress(), pdpe2->getPhysicalAddress());

    auto pde2 = pdpe2->getChild(pdpe2->getIndex(gfxAddress));
    EXPECT_EQ(pde1->getPhysicalAddress(), pde2->getPhysicalAddress());

    auto pte2 = pde2->getChild(pde2->getIndex(gfxAddress));
    EXPECT_EQ(pte1->getPhysicalAddress(), pte2->getPhysicalAddress());

    auto page2 = pte2->getChild(pte2->getIndex(gfxAddress));
    EXPECT_EQ(page1->getPhysicalAddress(), page2->getPhysicalAddress());
}

TEST_F(AubStreamTest, expectMemoryShouldntAlterPageTable) {
    uint8_t bytes[] = {'O', 'C', 'L', 0, 'N', 'E', 'O'};
    auto gfxAddress = 0xbadddadcu;

    PhysicalAddressAllocatorSimple allocator;
    PML4 ppgtt1(*gpu, &allocator, defaultMemoryBank);

    stream.writeMemory(&ppgtt1, {gfxAddress, bytes, sizeof(bytes), defaultMemoryBank, DataTypeHintValues::TraceNotype, 65536});

    EXPECT_NE(0u, ppgtt1.getPhysicalAddress());

    auto pdpe1 = ppgtt1.getChild(ppgtt1.getIndex(gfxAddress));
    EXPECT_NE(0u, pdpe1->getPhysicalAddress());

    auto pde1 = pdpe1->getChild(pdpe1->getIndex(gfxAddress));
    EXPECT_NE(0u, pde1->getPhysicalAddress());

    auto pte1 = pde1->getChild(pde1->getIndex(gfxAddress));
    EXPECT_NE(0u, pte1->getPhysicalAddress());

    auto page1 = pte1->getChild(pte1->getIndex(gfxAddress));
    EXPECT_NE(0u, page1->getPhysicalAddress());

    stream.expectMemory(&ppgtt1, gfxAddress, bytes, sizeof(bytes), 0);
    auto pdpe2 = ppgtt1.getChild(ppgtt1.getIndex(gfxAddress));
    EXPECT_EQ(pdpe1->getPhysicalAddress(), pdpe2->getPhysicalAddress());

    auto pde2 = pdpe2->getChild(pdpe2->getIndex(gfxAddress));
    EXPECT_EQ(pde1->getPhysicalAddress(), pde2->getPhysicalAddress());

    auto pte2 = pde2->getChild(pde2->getIndex(gfxAddress));
    EXPECT_EQ(pte1->getPhysicalAddress(), pte2->getPhysicalAddress());

    auto page2 = pte2->getChild(pte2->getIndex(gfxAddress));
    EXPECT_EQ(page1->getPhysicalAddress(), page2->getPhysicalAddress());
}

TEST_F(AubStreamTest, writeMemoryAndClonePageTablesShouldOnlyShareSamePagesForLastLevel) {
    uint8_t bytes[] = {'O', 'C', 'L', 0, 'N', 'E', 'O'};
    auto gfxAddress = 0xbadddadcu;

    PhysicalAddressAllocatorSimple allocator;
    PML4 ppgtt1(*gpu, &allocator, defaultMemoryBank);
    PML4 ppgtt2(*gpu, &allocator, defaultMemoryBank);

    PageTable *ppgttForCloning[] = {&ppgtt2};

    stream.writeMemoryAndClonePageTables(&ppgtt1, ppgttForCloning, 1, gfxAddress, bytes, sizeof(bytes), defaultMemoryBank, DataTypeHintValues::TraceNotype, 65536);

    EXPECT_NE(ppgtt1.getPhysicalAddress(), ppgtt2.getPhysicalAddress());

    auto pdpe1 = ppgtt1.getChild(ppgtt1.getIndex(gfxAddress));
    auto pdpe2 = ppgtt2.getChild(ppgtt2.getIndex(gfxAddress));
    EXPECT_NE(pdpe1->getPhysicalAddress(), pdpe2->getPhysicalAddress());

    auto pde1 = pdpe1->getChild(pdpe1->getIndex(gfxAddress));
    auto pde2 = pdpe2->getChild(pdpe2->getIndex(gfxAddress));
    EXPECT_NE(pde1->getPhysicalAddress(), pde2->getPhysicalAddress());

    auto pte1 = pde1->getChild(pde1->getIndex(gfxAddress));
    auto pte2 = pde2->getChild(pde2->getIndex(gfxAddress));
    EXPECT_NE(pte1->getPhysicalAddress(), pte2->getPhysicalAddress());

    auto page1 = pte1->getChild(pte1->getIndex(gfxAddress));
    auto page2 = pte2->getChild(pte2->getIndex(gfxAddress));
    EXPECT_EQ(page1->getPhysicalAddress(), page2->getPhysicalAddress());
    EXPECT_EQ(page1->isLocalMemory(), page2->isLocalMemory());
}

TEST_F(AubStreamTest, clonePageTablesShouldSetCorrectPageSize) {
    uint8_t bytes[] = {'O', 'C', 'L', 0, 'N', 'E', 'O'};
    uint64_t gfxAddress = 0x5009000;

    PhysicalAddressAllocatorSimple allocator(2, 1, localMemorySupportedInTests);
    PML4 ppgtt(*gpu, &allocator, defaultMemoryBank);
    size_t pageSize = 4096;

    std::vector<PageInfo> entries{
        {0x2003000, sizeof(bytes), ppgtt.getMemoryBank() != MEMORY_BANK_SYSTEM, ppgtt.getMemoryBank()},
        {0x2004000, sizeof(bytes), ppgtt.getMemoryBank() != MEMORY_BANK_SYSTEM, ppgtt.getMemoryBank()}};

    stream.cloneMemory(&ppgtt, entries, AllocationParams(gfxAddress, nullptr, sizeof(bytes), ppgtt.getMemoryBank(), 0, pageSize));
    stream.cloneMemory(&ppgtt, entries, AllocationParams(gfxAddress, nullptr, pageSize + sizeof(bytes), ppgtt.getMemoryBank(), 0, pageSize));

    for (auto pageId = 0; pageId < 2; pageId++) {
        auto gpuAddress = gfxAddress + pageId * pageSize;
        auto pdpe = ppgtt.getChild(ppgtt.getIndex(gpuAddress));
        EXPECT_NE(nullptr, pdpe);

        auto pde = pdpe->getChild(pdpe->getIndex(gpuAddress));
        EXPECT_NE(nullptr, pde);

        auto pte = reinterpret_cast<PTE *>(pde->getChild(pde->getIndex(gpuAddress)));
        EXPECT_NE(nullptr, pte);
        EXPECT_EQ(pageSize, pte->getPageSize());

        auto page = pte->getChild(pte->getIndex(gpuAddress));
        EXPECT_EQ(entries[pageId].physicalAddress, page->getPhysicalAddress());
        EXPECT_EQ(entries[pageId].isLocalMemory, page->isLocalMemory());

        auto physicalAddress = PageTableHelper::getPhysicalAddress(&ppgtt, gpuAddress);
        EXPECT_EQ(physicalAddress, page->getPhysicalAddress());
    }
}

TEST_F(AubStreamTest, writeMemoryReturnsPageTableEntriesWritten) {
    uint8_t bytes[] = {'O', 'C', 'L', 0, 'N', 'E', 'O'};
    uint64_t gfxAddress = 0x1000;

    PhysicalAddressAllocatorSimple allocator(2, 1, localMemorySupportedInTests);
    PML4 ppgtt1(*gpu, &allocator, MEMORY_BANK_0);

    auto entriesWritten = stream.writeMemory(&ppgtt1, {gfxAddress, bytes, sizeof(bytes), MEMORY_BANK_0, DataTypeHintValues::TraceNotype, 65536});
    EXPECT_EQ(1u, entriesWritten.size());

    auto physicalAddress = PageTableHelper::getPhysicalAddress(&ppgtt1, gfxAddress);
    EXPECT_NE(0u, physicalAddress);

    auto pageOffset = gfxAddress & (65536 - 1);
    EXPECT_EQ(physicalAddress, entriesWritten[0].physicalAddress - pageOffset);
    EXPECT_EQ(7u, entriesWritten[0].size);
    EXPECT_TRUE(entriesWritten[0].isLocalMemory);
}

TEST_F(AubStreamTest, freeMemoryShouldRemovePTEEntriesLocalMemory) {
    uint8_t bytes[] = {'O', 'C', 'L', 0, 'N', 'E', 'O'};
    uint64_t gfxAddress = 0x1000;

    PhysicalAddressAllocatorSimple allocator;
    PML4 ppgtt1(*gpu, &allocator, MEMORY_BANK_0);

    stream.writeMemory(&ppgtt1, {gfxAddress, bytes, sizeof(bytes), defaultMemoryBank, DataTypeHintValues::TraceNotype, 65536});

    auto physicalAddress = PageTableHelper::getPhysicalAddress(&ppgtt1, gfxAddress);
    EXPECT_NE(0u, physicalAddress);

    stream.freeMemory(&ppgtt1, gfxAddress, sizeof(bytes));

    auto pteEntry = PageTableHelper::getPTEEntry(&ppgtt1, gfxAddress);
    EXPECT_EQ(0u, pteEntry);
}

TEST_F(AubStreamTest, freeMemoryShouldRemovePTEEntriesSystemMemory) {
    uint8_t bytes[] = {'O', 'C', 'L', 0, 'N', 'E', 'O'};
    uint64_t gfxAddress = 0x1000;

    PhysicalAddressAllocatorSimple allocator;
    PML4 ppgtt1(*gpu, &allocator, MEMORY_BANK_SYSTEM);

    stream.writeMemory(&ppgtt1, {gfxAddress, bytes, sizeof(bytes), defaultMemoryBank, DataTypeHintValues::TraceNotype, 65536});

    auto physicalAddress = PageTableHelper::getPhysicalAddress(&ppgtt1, gfxAddress);
    EXPECT_NE(0u, physicalAddress);

    stream.freeMemory(&ppgtt1, gfxAddress, sizeof(bytes));

    auto pteEntry = PageTableHelper::getPTEEntry(&ppgtt1, gfxAddress);
    EXPECT_EQ(0u, pteEntry);
}

TEST_F(AubStreamTest, givenLargeAllocationSpanningMultiplePagesInSamePDEWhenWriteMemoryThenSharedInteriorNodesStreamedOnce) {
    const uint64_t gfxAddress = 0x1000;
    const size_t pageCount = 8;
    const size_t size = pageCount * 4096;
    std::vector<uint8_t> bytes(size, 0);

    PhysicalAddressAllocatorSimple allocator;
    PML4 ppgtt(*gpu, &allocator, MEMORY_BANK_SYSTEM);

    std::unordered_map<uint64_t, uint32_t> writeCount;
    ON_CALL(stream, writeDiscontiguousPages(::testing::An<const std::vector<PageEntryInfo> &>(), ::testing::_, ::testing::_))
        .WillByDefault(::testing::Invoke([&](const std::vector<PageEntryInfo> &entries, int, int) {
            for (auto &e : entries) {
                writeCount[e.physicalAddress]++;
                streamedEntries[e.physicalAddress] = e.tableEntry;
            }
        }));

    stream.writeMemory(&ppgtt, {gfxAddress, bytes.data(), size, MEMORY_BANK_SYSTEM, DataTypeHintValues::TraceNotype, 4096});

    for (auto &[addr, count] : writeCount) {
        EXPECT_EQ(1u, count) << "Page table entry at offset 0x" << std::hex << addr
                             << " was written " << count << " times";
    }
    for (size_t i = 0; i < pageCount; i++) {
        EXPECT_TRUE(isFullyStreamed(ppgtt, gfxAddress + i * 4096, streamedEntries));
    }
}

TEST_F(AubStreamTest, givenPreviousPageTablesWhenNewPageSizeReservedWithTheSameGfxAddressThenEntryIsUpdated) {
    uint8_t bytes[] = {'O', 'C', 'L', 0, 'N', 'E', 'O'};
    uint64_t gfxAddress = 0x1000;

    PhysicalAddressAllocatorSimple allocator;
    PML4 ppgtt1(*gpu, &allocator, MEMORY_BANK_SYSTEM);

    stream.writeMemory(&ppgtt1, {gfxAddress, bytes, sizeof(bytes), defaultMemoryBank, DataTypeHintValues::TraceNotype, 64 * KB});

    auto physicalAddress = PageTableHelper::getPhysicalAddress(&ppgtt1, gfxAddress);
    auto pteEntry = PageTableHelper::getPTEEntry(&ppgtt1, gfxAddress);
    EXPECT_NE(0u, physicalAddress);
    EXPECT_TRUE(pteEntry & toBitValue(PpgttEntryBits::intermediatePageSizeBit));

    stream.freeMemory(&ppgtt1, gfxAddress, sizeof(bytes));

    // Change PageSize
    stream.writeMemory(&ppgtt1, {gfxAddress, bytes, sizeof(bytes), defaultMemoryBank, DataTypeHintValues::TraceNotype, 4 * KB});

    auto physicalAddress2 = PageTableHelper::getPhysicalAddress(&ppgtt1, gfxAddress);
    auto pteEntry2 = PageTableHelper::getPTEEntry(&ppgtt1, gfxAddress);
    EXPECT_NE(0u, physicalAddress2);
    EXPECT_NE(pteEntry, pteEntry2);
    EXPECT_FALSE(pteEntry2 & toBitValue(PpgttEntryBits::intermediatePageSizeBit));
}

TEST_F(AubStreamTest, givenMultiplePagesInSinglePteWhenPartOfMemoryFreedThenPteIsNotDeleted) {
    const size_t fullSize = 3 * 4 * KB;
    const size_t halfSize = fullSize / 2;
    auto bytes = std::make_unique<uint8_t[]>(fullSize);

    uint64_t gfxAddress = (1 << 20) - halfSize;

    PhysicalAddressAllocatorSimple allocator;
    PML4 ppgtt1(*gpu, &allocator, MEMORY_BANK_SYSTEM);

    stream.writeMemory(&ppgtt1, {gfxAddress, bytes.get(), fullSize, MEMORY_BANK_SYSTEM, DataTypeHintValues::TraceNotype, 4 * KB});

    auto physicalAddress = PageTableHelper::getPhysicalAddress(&ppgtt1, gfxAddress);
    auto pteEntry = PageTableHelper::getPTEEntry(&ppgtt1, gfxAddress);
    EXPECT_NE(0u, physicalAddress);
    EXPECT_TRUE(pteEntry & toBitValue(PpgttEntryBits::presentBit));

    stream.freeMemory(&ppgtt1, gfxAddress, halfSize);

    physicalAddress = PageTableHelper::getPhysicalAddress(&ppgtt1, gfxAddress);
    EXPECT_EQ(0u, physicalAddress);

    auto physicalAddress2 = PageTableHelper::getPhysicalAddress(&ppgtt1, gfxAddress + halfSize);
    auto pteEntry2 = PageTableHelper::getPTEEntry(&ppgtt1, gfxAddress + halfSize);
    EXPECT_NE(0u, physicalAddress2);
    EXPECT_EQ(pteEntry, pteEntry2);
    EXPECT_TRUE(pteEntry2 & toBitValue(PpgttEntryBits::presentBit));
}

TEST_F(AubStreamTest, givenLocalMemoryWhenCloningMemoryThenPageWalkEntriesAreWrittenToStreamAndPTEIsNotWrittenWithMemory) {
    uint8_t bytes[] = {'O', 'C', 'L', 0, 'N', 'E', 'O'};
    uint64_t gfxAddress = 0x1000;

    PhysicalAddressAllocatorSimple allocator;
    PML4 ppgtt(*gpu, &allocator, MEMORY_BANK_0);
    bool isLocalMemoryPage = true;

    EXPECT_CALL(stream, writeDiscontiguousPages(_, AddressSpaceValues::TraceLocal, DataTypeHintValues::TracePpgttLevel1)).Times(1);
    EXPECT_CALL(stream, writeDiscontiguousPages(_, AddressSpaceValues::TraceLocal, DataTypeHintValues::TracePpgttLevel2)).Times(1);
    EXPECT_CALL(stream, writeDiscontiguousPages(_, AddressSpaceValues::TraceLocal, DataTypeHintValues::TracePpgttLevel3)).Times(1);
    EXPECT_CALL(stream, writeDiscontiguousPages(_, AddressSpaceValues::TraceLocal, DataTypeHintValues::TracePpgttLevel4)).Times(1);

    EXPECT_CALL(stream, writeDiscontiguousPages(_, _, _, DataTypeHintValues::TraceNotype)).Times(0);

    std::vector<PageInfo> entries;
    PageInfo info = {0x2003000, sizeof(bytes), isLocalMemoryPage, ppgtt.getMemoryBank()};
    entries.push_back(info);

    stream.cloneMemory(&ppgtt, entries, AllocationParams(gfxAddress, nullptr, sizeof(bytes), MEMORY_BANK_SYSTEM, 0, 65536));
}

TEST_F(AubStreamTest, givenSystemMemoryWhenCloningMemoryThenPageWalkEntriesAreWrittenToStreamAndPTEIsNotWrittenWithMemory) {
    uint8_t bytes[] = {'O', 'C', 'L', 0, 'N', 'E', 'O'};
    uint64_t gfxAddress = 0x1000;

    PhysicalAddressAllocatorSimple allocator;
    PML4 ppgtt(*gpu, &allocator, MEMORY_BANK_SYSTEM);
    bool isLocalMemoryPage = false;

    EXPECT_CALL(stream, writeDiscontiguousPages(_, AddressSpaceValues::TracePml4Entry, DataTypeHintValues::TraceNotype)).Times(1);
    EXPECT_CALL(stream, writeDiscontiguousPages(_, AddressSpaceValues::TracePhysicalPdpEntry, DataTypeHintValues::TraceNotype)).Times(1);
    EXPECT_CALL(stream, writeDiscontiguousPages(_, AddressSpaceValues::TracePpgttPdEntry, DataTypeHintValues::TraceNotype)).Times(1);
    EXPECT_CALL(stream, writeDiscontiguousPages(_, AddressSpaceValues::TracePpgttEntry, DataTypeHintValues::TraceNotype)).Times(1);

    EXPECT_CALL(stream, writeDiscontiguousPages(_, _, _, DataTypeHintValues::TraceNotype)).Times(0);

    std::vector<PageInfo> entries;
    PageInfo info = {0x2003000, sizeof(bytes), isLocalMemoryPage, ppgtt.getMemoryBank()};
    entries.push_back(info);

    stream.cloneMemory(&ppgtt, entries, AllocationParams(gfxAddress, nullptr, sizeof(bytes), MEMORY_BANK_SYSTEM, 0, 65536));
}

TEST_F(AubStreamTest, givenLocalMemoryWhenWriteMemoryAndClonePageTablesIsCalledThenPagesAreWrittenToStream) {
    uint8_t bytes[] = {'O', 'C', 'L', 0, 'N', 'E', 'O'};
    auto gfxAddress = 0x1000;

    PhysicalAddressAllocatorSimple allocator;
    PML4 ppgtt(*gpu, &allocator, MEMORY_BANK_0);
    PML4 ppgttCloned(*gpu, &allocator, MEMORY_BANK_1);

    EXPECT_CALL(stream, writeDiscontiguousPages(_, AddressSpaceValues::TraceLocal, DataTypeHintValues::TracePpgttLevel1)).Times(2);
    EXPECT_CALL(stream, writeDiscontiguousPages(_, AddressSpaceValues::TraceLocal, DataTypeHintValues::TracePpgttLevel2)).Times(2);
    EXPECT_CALL(stream, writeDiscontiguousPages(_, AddressSpaceValues::TraceLocal, DataTypeHintValues::TracePpgttLevel3)).Times(2);
    EXPECT_CALL(stream, writeDiscontiguousPages(_, AddressSpaceValues::TraceLocal, DataTypeHintValues::TracePpgttLevel4)).Times(2);

    EXPECT_CALL(stream, writeDiscontiguousPages(bytes, sizeof(bytes), _, DataTypeHintValues::TraceNotype)).Times(1);

    PageTable *ppgttForCloning[] = {&ppgttCloned};

    stream.writeMemoryAndClonePageTables(&ppgtt, ppgttForCloning, 1, gfxAddress, bytes, sizeof(bytes), MEMORY_BANK_0, DataTypeHintValues::TraceNotype, 65536);
}

TEST_F(AubStreamTest, givenSystem64KBMemoryWhenWriteAndClonePageTablesThenBothPageTablesAreFullyStreamedForSamePhysicalPages) {
    const uint64_t gfxAddress = 0x1000;

    PhysicalAddressAllocatorSimple allocator;
    PML4 ppgttSrc(*gpu, &allocator, MEMORY_BANK_SYSTEM);
    PML4 ppgttDst(*gpu, &allocator, MEMORY_BANK_SYSTEM);

    PageTable *ppgttForCloning[] = {&ppgttDst};
    stream.writeMemoryAndClonePageTables(&ppgttSrc, ppgttForCloning, 1, gfxAddress, nullptr, 65536, MEMORY_BANK_SYSTEM, DataTypeHintValues::TraceNotype, 65536);

    EXPECT_TRUE(isFullyStreamed(ppgttSrc, gfxAddress, streamedEntries));
    EXPECT_TRUE(isFullyStreamed(ppgttDst, gfxAddress, streamedEntries));
    EXPECT_EQ(PageTableHelper::getPhysicalAddress(&ppgttSrc, gfxAddress),
              PageTableHelper::getPhysicalAddress(&ppgttDst, gfxAddress));
}

TEST_F(AubStreamTest, givenPreReservedMemoryWhenMapGpuVaThenPageTableIsFullyStreamedAtExpectedPhysicalAddress) {
    const uint64_t gfxAddress = 0x1000;
    const size_t pageSize = 4096;

    PhysicalAddressAllocatorSimple allocator;
    PML4 ppgtt(*gpu, &allocator, MEMORY_BANK_SYSTEM);

    const uint64_t physicalAddress = allocator.reservePhysicalMemory(MEMORY_BANK_SYSTEM, pageSize, pageSize);

    stream.AubStream::mapGpuVa(&ppgtt, {gfxAddress, nullptr, pageSize, MEMORY_BANK_SYSTEM, 0, pageSize}, physicalAddress);

    EXPECT_TRUE(isFullyStreamed(ppgtt, gfxAddress, streamedEntries));
    EXPECT_EQ(physicalAddress, PageTableHelper::getPhysicalAddress(&ppgtt, gfxAddress));
}

TEST_F(AubStreamTest, givenExisting64KBPTEWhenConflicting2MBRequestedThenPTEStructureIsPreservedAndAllEntriesStreamed) {
    TEST_REQUIRES(localMemorySupportedInTests);
    TEST_REQUIRES(gpu->isMemorySupported(MEMORY_BANK_0, Page2MB::pageSize2MB));

    const uint64_t gfxAddress64KB = 0x210000;
    const uint64_t gfxAddress2MB = 0x200000;

    PhysicalAddressAllocatorSimple allocator(2, aub_stream::GB, true);
    PML4 ppgtt(*gpu, &allocator, MEMORY_BANK_0);

    stream.writeMemory(&ppgtt, {gfxAddress64KB, nullptr, 65536, MEMORY_BANK_0, DataTypeHintValues::TraceNotype, 65536});
    auto entries = stream.writeMemory(&ppgtt, {gfxAddress2MB, nullptr, Page2MB::pageSize2MB, MEMORY_BANK_0, DataTypeHintValues::TraceNotype, Page2MB::pageSize2MB});

    // 2MB/64KB = 32 data pages (PTE structure preserved - no Page2MB collapse)
    EXPECT_EQ(32u, entries.size());

    auto *pdp = ppgtt.getChild(ppgtt.getIndex(gfxAddress2MB));
    ASSERT_NE(nullptr, pdp);
    auto *pde = pdp->getChild(pdp->getIndex(gfxAddress2MB));
    ASSERT_NE(nullptr, pde);
    auto *pte = pde->getChild(pde->getIndex(gfxAddress2MB));
    ASSERT_NE(nullptr, pte);
    EXPECT_NE(Page2MB::pageSize2MB, pte->getPageSize());

    // Both 64KB addresses are reachable through the streamed page table
    EXPECT_TRUE(isFullyStreamed(ppgtt, gfxAddress64KB, streamedEntries));
    EXPECT_TRUE(isFullyStreamed(ppgtt, gfxAddress2MB, streamedEntries));
}

TEST_F(AubStreamTest, givenConflictAt64KBPDEWhen2MBRequestedThenSubsequentPDEsRecover2MBPages) {
    TEST_REQUIRES(localMemorySupportedInTests);
    TEST_REQUIRES(gpu->isMemorySupported(MEMORY_BANK_0, Page2MB::pageSize2MB));

    const uint64_t conflictAddress = 0x210000;
    const uint64_t gfxAddress = 0x200000;
    const size_t size = 3 * Page2MB::pageSize2MB;

    PhysicalAddressAllocatorSimple allocator(2, aub_stream::GB, true);
    PML4 ppgtt(*gpu, &allocator, MEMORY_BANK_0);

    stream.writeMemory(&ppgtt, {conflictAddress, nullptr, 65536, MEMORY_BANK_0, DataTypeHintValues::TraceNotype, 65536});
    auto entries = stream.writeMemory(&ppgtt, {gfxAddress, nullptr, size, MEMORY_BANK_0, DataTypeHintValues::TraceNotype, Page2MB::pageSize2MB});

    // PDE 0: 32 entries (64KB fallback) + PDE 1,2: 1 entry each (2MB)
    EXPECT_EQ(34u, entries.size());

    // PDE 1 and 2 must have allocated 2MB pages
    auto *pdp = ppgtt.getChild(ppgtt.getIndex(0x400000));
    ASSERT_NE(nullptr, pdp);
    auto *pde = pdp->getChild(pdp->getIndex(0x400000));
    ASSERT_NE(nullptr, pde);

    auto *page2 = pde->getChild(pde->getIndex(0x400000));
    ASSERT_NE(nullptr, page2);
    EXPECT_EQ(Page2MB::pageSize2MB, page2->getPageSize());

    auto *page3 = pde->getChild(pde->getIndex(0x600000));
    ASSERT_NE(nullptr, page3);
    EXPECT_EQ(Page2MB::pageSize2MB, page3->getPageSize());

    // 64KB conflict address reachable through streamed page table
    EXPECT_TRUE(isFullyStreamed(ppgtt, conflictAddress, streamedEntries));
}

TEST_F(AubStreamTest, givenAlreadyMappedMemoryWhenWriteMemoryThenNoPageTableEntriesAreRestreamed) {
    uint8_t bytes[] = {'O', 'C', 'L', 0, 'N', 'E', 'O'};
    uint64_t gfxAddress = 0x1000;

    PhysicalAddressAllocatorSimple allocator;
    PML4 ppgtt(*gpu, &allocator, MEMORY_BANK_SYSTEM);

    stream.writeMemory(&ppgtt, {gfxAddress, bytes, sizeof(bytes), MEMORY_BANK_SYSTEM, DataTypeHintValues::TraceNotype, 65536});

    // All nodes are now clean (pendingWrite=false).
    // A second write to the same address must not add any PT entries to the stream.
    int ptWriteCount = 0;
    ON_CALL(stream, writeDiscontiguousPages(::testing::An<const std::vector<PageEntryInfo> &>(), ::testing::_, ::testing::_))
        .WillByDefault(::testing::Invoke([&](const std::vector<PageEntryInfo> &entries, int, int) {
            ptWriteCount += static_cast<int>(entries.size());
        }));
    stream.writeMemory(&ppgtt, {gfxAddress, bytes, sizeof(bytes), MEMORY_BANK_SYSTEM, DataTypeHintValues::TraceNotype, 65536});

    EXPECT_EQ(0, ptWriteCount);
}

TEST_F(AubStreamTest, givenTwoWritesToSamePDEWhenSecondWriteThenOnlyNewPTEIsStreamed) {
    uint8_t bytes[] = {'O', 'C', 'L', 0, 'N', 'E', 'O'};
    uint64_t va1 = 0x1000;  // PDE[0]->PTE64KB, slot 0
    uint64_t va2 = 0x11000; // PDE[0]->PTE64KB, slot 1 - shares PDE and PTE64KB node with va1

    PhysicalAddressAllocatorSimple allocator;
    PML4 ppgtt(*gpu, &allocator, MEMORY_BANK_SYSTEM);

    stream.writeMemory(&ppgtt, {va1, bytes, sizeof(bytes), MEMORY_BANK_SYSTEM, DataTypeHintValues::TraceNotype, 65536});

    // Second write shares PML4/PDP/PDE with va1 - only the new PTE for va2 should be added.
    int ptWriteCount = 0;
    ON_CALL(stream, writeDiscontiguousPages(::testing::An<const std::vector<PageEntryInfo> &>(), ::testing::_, ::testing::_))
        .WillByDefault(::testing::Invoke([&](const std::vector<PageEntryInfo> &entries, int, int) {
            ptWriteCount += static_cast<int>(entries.size());
            for (auto &e : entries)
                streamedEntries[e.physicalAddress] = e.tableEntry;
        }));
    stream.writeMemory(&ppgtt, {va2, bytes, sizeof(bytes), MEMORY_BANK_SYSTEM, DataTypeHintValues::TraceNotype, 65536});

    EXPECT_EQ(1, ptWriteCount);
    EXPECT_TRUE(isFullyStreamed(ppgtt, va2, streamedEntries));
}

TEST_F(AubStreamTest, givenAllPossibilitiesToTbxTools) {
    EXPECT_EQ(IsAnyTbxMode(mode::aubFile), false);
    EXPECT_EQ(IsAnyTbxMode(mode::tbx), true);
    EXPECT_EQ(IsAnyTbxMode(mode::aubFileAndTbx), true);
    EXPECT_EQ(IsAnyTbxMode(mode::tbxShm), true);
    EXPECT_EQ(IsAnyTbxMode(mode::tbxShm3), true);
    EXPECT_EQ(IsAnyTbxShmMode(mode::aubFile), false);
    EXPECT_EQ(IsAnyTbxShmMode(mode::tbx), false);
    EXPECT_EQ(IsAnyTbxShmMode(mode::aubFileAndTbx), false);
    EXPECT_EQ(IsAnyTbxShmMode(mode::tbxShm), true);
    EXPECT_EQ(IsAnyTbxShmMode(mode::tbxShm3), true);
}

TEST_F(AubStreamTest, givenEveryStreamModeWhenCheckingAubFileModeThenOnlyModesRecordingAubFileAreReported) {
    EXPECT_TRUE(IsAnyAubFileMode(mode::aubFile));
    EXPECT_TRUE(IsAnyAubFileMode(mode::aubFileAndTbx));
    EXPECT_TRUE(IsAnyAubFileMode(mode::aubFileAndShm));
    EXPECT_TRUE(IsAnyAubFileMode(mode::aubFileAndShm4));
    EXPECT_FALSE(IsAnyAubFileMode(mode::tbx));
    EXPECT_FALSE(IsAnyAubFileMode(mode::tbxShm));
    EXPECT_FALSE(IsAnyAubFileMode(mode::tbxShm3));
    EXPECT_FALSE(IsAnyAubFileMode(mode::tbxShm4));
    EXPECT_FALSE(IsAnyAubFileMode(mode::null));
}

using AubStreamTest32 = AubStreamTest;

TEST_F(AubStreamTest32, freeMemoryShouldRemovePTEEntries) {
    uint8_t bytes[] = {'O', 'C', 'L', 0, 'N', 'E', 'O'};
    uint64_t gfxAddress = 0x1000;

    PhysicalAddressAllocatorSimple allocator;
    PDP4 ppgtt1(*gpu, &allocator, defaultMemoryBank);

    stream.writeMemory(&ppgtt1, {gfxAddress, bytes, sizeof(bytes), defaultMemoryBank, DataTypeHintValues::TraceNotype, 65536});

    auto physicalAddress = PageTableHelper::getPhysicalAddress(&ppgtt1, gfxAddress);
    EXPECT_NE(0u, physicalAddress);

    stream.freeMemory(&ppgtt1, gfxAddress, sizeof(bytes));

    auto pteEntry = PageTableHelper::getPTEEntry(&ppgtt1, gfxAddress);
    EXPECT_EQ(0u, pteEntry);
}

TEST_F(AubStreamTest32, givenPreviousPageTablesWhenNewPageSizeReservedWithTheSameGfxAddressThenEntryIsUpdated) {
    uint8_t bytes[] = {'O', 'C', 'L', 0, 'N', 'E', 'O'};
    uint64_t gfxAddress = 0x1000;

    PhysicalAddressAllocatorSimple allocator;
    PDP4 ppgtt1(*gpu, &allocator, defaultMemoryBank);

    stream.writeMemory(&ppgtt1, {gfxAddress, bytes, sizeof(bytes), defaultMemoryBank, DataTypeHintValues::TraceNotype, 64 * KB});

    auto physicalAddress = PageTableHelper::getPhysicalAddress(&ppgtt1, gfxAddress);
    auto pteEntry = PageTableHelper::getPTEEntry(&ppgtt1, gfxAddress);
    EXPECT_NE(0u, physicalAddress);
    EXPECT_TRUE(pteEntry & toBitValue(PpgttEntryBits::intermediatePageSizeBit));

    stream.freeMemory(&ppgtt1, gfxAddress, sizeof(bytes));

    // Change PageSize
    stream.writeMemory(&ppgtt1, {gfxAddress, bytes, sizeof(bytes), defaultMemoryBank, DataTypeHintValues::TraceNotype, 4 * KB});

    auto physicalAddress2 = PageTableHelper::getPhysicalAddress(&ppgtt1, gfxAddress);
    auto pteEntry2 = PageTableHelper::getPTEEntry(&ppgtt1, gfxAddress);
    EXPECT_NE(0u, physicalAddress2);
    EXPECT_NE(pteEntry, pteEntry2);
    EXPECT_FALSE(pteEntry2 & toBitValue(PpgttEntryBits::intermediatePageSizeBit));
}

TEST_F(AubStreamTest32, writeMemoryWithNullPointerReservesMemoryInPPGTT) {
    uint64_t gfxAddress = 0x1000;

    PhysicalAddressAllocatorSimple allocator;
    PDP4 ppgtt1(*gpu, &allocator, defaultMemoryBank);

    // Shouldnt be writing any memory only reserving GPUVA
    EXPECT_CALL(stream, writeDiscontiguousPages(_, _, _, _)).Times(0);

    stream.writeMemory(&ppgtt1, {gfxAddress, nullptr, sizeof(uint32_t), defaultMemoryBank, DataTypeHintValues::TraceNotype, 65536});

    auto physicalAddress = PageTableHelper::getPhysicalAddress(&ppgtt1, gfxAddress);
    EXPECT_NE(0u, physicalAddress);
}

TEST_F(AubStreamTest32, writeMemoryWithNullPointerReservesMemoryInGGTT) {
    auto gfxAddress = 0x1000;

    PhysicalAddressAllocatorSimple allocator;
    GGTT ggtt(*gpu, &allocator, defaultMemoryBank);

    // Shouldnt be writing any memory only reserving GPUVA
    EXPECT_CALL(stream, writeDiscontiguousPages(_, _, _, _)).Times(0);

    stream.writeMemory(&ggtt, gfxAddress, nullptr, sizeof(uint32_t), defaultMemoryBank, DataTypeHintValues::TraceNotype, 4096);

    auto physicalAddress = PageTableHelper::getPhysicalAddress(&ggtt, gfxAddress);
    EXPECT_NE(0u, physicalAddress);
}

TEST_F(AubStreamTest, givenGGTT64KBPageEntriesAre4KBAndArePhysicallyContiguous) {
    auto gfxAddress = 0x00000000;

    PhysicalAddressAllocatorSimple allocator;
    GGTT ggtt(*gpu, &allocator, defaultMemoryBank);

    // Force misalignment
    allocator.reservePhysicalMemory(defaultMemoryBank, 4096u, 65536u);

    stream.writeMemory(&ggtt, gfxAddress, nullptr, sizeof(uint32_t), defaultMemoryBank, DataTypeHintValues::TraceNotype, 65536u);

    auto physicalAddress = ggtt.getChild(0)->getPhysicalAddress();
    EXPECT_EQ(0u, physicalAddress & 0xffff);
    for (int i = 1; i < 16; i++) {
        auto child = ggtt.getChild(i);
        ASSERT_NE(nullptr, child);
        ASSERT_EQ(physicalAddress + i * 4096, child->getPhysicalAddress());
    }
}

using AubFileStreamTest = ::testing::Test;

HWTEST_F(AubFileStreamTest, givenCoreFamilyXeHpOrAboveWhenAubFileStreamIsInitializedThenDumpBinIsSupported, (HwMatcher::And<HwMatcher::coreAboveEqualXeHp, HwMatcher::coreBelowEqualXeHpgCore>)) {
    WhiteBox<AubFileStream> stream;
    stream.init(SteppingValues::A, *gpu);

    EXPECT_TRUE(stream.dumpBinSupported);
}

HWTEST_F(AubFileStreamTest, givenCoreFamilyXeHpOrAboveWhenAubFileStreamIsInitializedThenDumpSurfaceIsSupported, (HwMatcher::And<HwMatcher::coreAboveEqualXeHp, HwMatcher::coreBelowEqualXeHpgCore>)) {
    WhiteBox<AubFileStream> stream;
    stream.init(SteppingValues::A, *gpu);

    EXPECT_TRUE(stream.dumpSurfaceSupported);
}

TEST_F(AubFileStreamTest, givenErrorLogLevelWhenOperationFailsThenErrorIsPrinted) {
    if (Settings::disabled()) {
        GTEST_SKIP();
    }
    auto settings = std::make_unique<Settings>();
    VariableBackup<Settings *> backup(&globalSettings);
    globalSettings = settings.get();
    globalSettings->LogLevel.set(LogLevels::error);

    WhiteBox<AubFileStream> stream;

    errno = 0;
    stream.init(SteppingValues::A, *gpu);

    ::testing::internal::CaptureStdout();
    char temp = 0;
    stream.fileHandle.write(&temp, 1);
    stream.fileHandle.flush();
    std::string output = testing::internal::GetCapturedStdout();
    EXPECT_THAT(output, ::testing::HasSubstr("[ERROR] write() to file failed\n"));
    EXPECT_THAT(output, ::testing::HasSubstr("[ERROR] flush() to file failed\n"));
}

TEST_F(AubFileStreamTest, givenThrowOnErrorWhenOperationFailsThenExcepionIsThrown) {
    WhiteBox<AubFileStream> stream;
    stream.enableThrowOnError(true);
    stream.init(SteppingValues::A, *gpu);
    char temp = 0;
    EXPECT_THROW(stream.fileHandle.write(&temp, 1);, std::runtime_error);
}

TEST_F(AubFileStreamTest, givenNonEmptyTmpWriteBufferWhenInitIsCalledThenTmpWriteBufferIsFlushed) {
    struct MyMockAubFileStream : AubFileStream {
        MOCK_METHOD2(write, void(const char *buffer, std::streamsize size));
    };
    MyMockAubFileStream stream;
    stream.tmpWriteBuffer.push_back(123);

    EXPECT_CALL(stream, write(_, _)).Times(::testing::AtLeast(1));
    EXPECT_CALL(stream, write(stream.tmpWriteBuffer.data(), stream.tmpWriteBuffer.size())).Times(1);

    stream.init(SteppingValues::A, *gpu);

    EXPECT_EQ(stream.tmpWriteBuffer.size(), 0);
}

TEST_F(AubFileStreamTest, givenClosedStreamWhenWriteIsCalledThenDataIsWrittenToTmpWriteBuffer) {
    WhiteBox<AubFileStream> stream;
    char buffer[] = {123, 124, 125};
    stream.write(buffer, sizeof(buffer));

    EXPECT_EQ(stream.tmpWriteBuffer.size(), sizeof(buffer));
    EXPECT_EQ(memcmp(stream.tmpWriteBuffer.data(), buffer, sizeof(buffer)), 0);
}

TEST_F(AubFileStreamTest, givenCommentExceeding16BitDwordCountWhenAddCommentThenItIsSplitIntoValidRecords) {
    WhiteBox<AubFileStream> stream;

    const size_t messageChars = 0x50000;
    const std::string message(messageChars, 'A');

    stream.addComment(message.c_str());

    const auto &buf = stream.tmpWriteBuffer;
    std::string reconstructed;
    size_t offset = 0;
    size_t recordCount = 0;

    while (offset + 2 * sizeof(uint32_t) <= buf.size()) {
        CmdServicesMemTraceComment header = {};
        memcpy(&header, buf.data() + offset, 2 * sizeof(uint32_t));

        EXPECT_TRUE(header.matchesHeader());
        EXPECT_LE(header.dwordCount, 0xFFFFu);

        const size_t messageDwords = header.dwordCount - 1;
        const size_t messageBytes = messageDwords * sizeof(uint32_t);
        const char *msg = buf.data() + offset + 2 * sizeof(uint32_t);
        reconstructed.append(msg, messageBytes);

        offset += 2 * sizeof(uint32_t) + messageBytes;
        ++recordCount;
    }

    EXPECT_GT(recordCount, 1u);
    EXPECT_EQ(offset, buf.size());

    reconstructed.resize(strlen(reconstructed.c_str()));
    EXPECT_EQ(reconstructed, message);
}

TEST_F(AubFileStreamTest, givenSmallCommentWhenAddCommentThenSingleRecordIsEmitted) {
    WhiteBox<AubFileStream> stream;
    const std::string message = "<KernelInfo>\nname: foo\n";

    stream.addComment(message.c_str());

    const auto &buf = stream.tmpWriteBuffer;
    CmdServicesMemTraceComment header = {};
    ASSERT_GE(buf.size(), 2 * sizeof(uint32_t));
    memcpy(&header, buf.data(), 2 * sizeof(uint32_t));

    EXPECT_TRUE(header.matchesHeader());
    const size_t recordBytes = 2 * sizeof(uint32_t) + (header.dwordCount - 1) * sizeof(uint32_t);
    EXPECT_EQ(buf.size(), recordBytes);
    EXPECT_STREQ(buf.data() + 2 * sizeof(uint32_t), message.c_str());
}

using ComparisonValues = CmdServicesMemTraceMemoryPoll::ComparisonValues;

TEST_F(AubStreamTest, givenComparisonModesWhenCompareMemoryIsCalledThenCorrectResultIsReturned) {
    // Equal
    EXPECT_TRUE(stream.compareMemory(10, 10, ComparisonValues::Equal));
    EXPECT_FALSE(stream.compareMemory(10, 20, ComparisonValues::Equal));

    // NotEqual
    EXPECT_TRUE(stream.compareMemory(10, 20, ComparisonValues::NotEqual));
    EXPECT_FALSE(stream.compareMemory(10, 10, ComparisonValues::NotEqual));

    // Greater
    EXPECT_TRUE(stream.compareMemory(20, 10, ComparisonValues::Greater));
    EXPECT_FALSE(stream.compareMemory(10, 20, ComparisonValues::Greater));
    EXPECT_FALSE(stream.compareMemory(10, 10, ComparisonValues::Greater));

    // GreaterEqual
    EXPECT_TRUE(stream.compareMemory(20, 10, ComparisonValues::GreaterEqual));
    EXPECT_TRUE(stream.compareMemory(10, 10, ComparisonValues::GreaterEqual));
    EXPECT_FALSE(stream.compareMemory(10, 20, ComparisonValues::GreaterEqual));

    // Less
    EXPECT_TRUE(stream.compareMemory(10, 20, ComparisonValues::Less));
    EXPECT_FALSE(stream.compareMemory(20, 10, ComparisonValues::Less));
    EXPECT_FALSE(stream.compareMemory(10, 10, ComparisonValues::Less));

    // LessEqual
    EXPECT_TRUE(stream.compareMemory(10, 20, ComparisonValues::LessEqual));
    EXPECT_TRUE(stream.compareMemory(10, 10, ComparisonValues::LessEqual));
    EXPECT_FALSE(stream.compareMemory(20, 10, ComparisonValues::LessEqual));
}

TEST_F(AubStreamTest, givenGgttWhenMemoryPollIsCalledThenProtectedMemoryPollIsCalledWithCorrectParams) {
    uint64_t gfxAddress = 0x1000;
    uint32_t expectedValue = 0x12345678;
    uint32_t compareMode = ComparisonValues::Equal;

    PhysicalAddressAllocatorSimple allocator;
    GGTT ggtt(*gpu, &allocator, defaultMemoryBank);

    stream.writeMemory(&ggtt, gfxAddress, &expectedValue, sizeof(expectedValue), defaultMemoryBank, DataTypeHintValues::TraceNotype, 4096);

    EXPECT_CALL(stream, memoryPoll(::testing::SizeIs(1), expectedValue, compareMode)).Times(1);

    stream.AubStream::gttMemoryPoll(&ggtt, gfxAddress, expectedValue, compareMode);
}

TEST_F(AubStreamTest, givenDifferentCompareModesWhenMemoryPollIsCalledThenCompareModeIsPassedCorrectly) {
    uint64_t gfxAddress = 0x1000;
    uint32_t expectedValue = 0x12345678;

    PhysicalAddressAllocatorSimple allocator;
    GGTT ggtt(*gpu, &allocator, defaultMemoryBank);

    stream.writeMemory(&ggtt, gfxAddress, &expectedValue, sizeof(expectedValue), defaultMemoryBank, DataTypeHintValues::TraceNotype, 4096);

    const std::vector<uint32_t> compareModes = {
        ComparisonValues::Equal,
        ComparisonValues::NotEqual,
        ComparisonValues::Less,
        ComparisonValues::LessEqual,
        ComparisonValues::Greater,
        ComparisonValues::GreaterEqual};

    for (auto compareMode : compareModes) {
        EXPECT_CALL(stream, memoryPoll(_, expectedValue, compareMode)).Times(1);
        stream.AubStream::gttMemoryPoll(&ggtt, gfxAddress, expectedValue, compareMode);
    }
}

struct AubTbxStreamTest : public MockAubStreamFixture, public ::testing::Test {
    void SetUp() override {
        MockAubStreamFixture::SetUp();
    }

    void TearDown() override {
        MockAubStreamFixture::TearDown();
    }

    MockAubFileStream aubFileStream;
    MockTbxStream tbxStream;
};

TEST_F(AubTbxStreamTest, givenAubTbxStreamWhenMemoryPollWithGgttIsCalledThenBothStreamsAreCalled) {
    AubTbxStream aubTbxStream(aubFileStream, tbxStream);

    uint64_t gfxAddress = 0x1000;
    uint32_t expectedValue = 0x12345678;
    uint32_t compareMode = ComparisonValues::Equal;

    PhysicalAddressAllocatorSimple allocator;
    GGTT ggtt(*gpu, &allocator, defaultMemoryBank);

    aubTbxStream.writeMemory(&ggtt, gfxAddress, &expectedValue, sizeof(expectedValue), defaultMemoryBank, DataTypeHintValues::TraceNotype, 4096);

    EXPECT_CALL(aubFileStream, memoryPoll(::testing::SizeIs(1), expectedValue, compareMode)).Times(1);
    EXPECT_CALL(tbxStream, memoryPoll(::testing::SizeIs(1), expectedValue, compareMode)).Times(1);

    aubTbxStream.gttMemoryPoll(&ggtt, gfxAddress, expectedValue, compareMode);
}

TEST_F(AubTbxStreamTest, givenAubTbxStreamWithPausedAubFileStreamWhenMemoryPollWithGgttIsCalledThenOnlyTbxStreamIsCalled) {
    AubTbxStream aubTbxStream(aubFileStream, tbxStream);
    aubTbxStream.pauseAubFileStream(true);

    uint64_t gfxAddress = 0x1000;
    uint32_t expectedValue = 0x12345678;
    uint32_t compareMode = ComparisonValues::NotEqual;

    PhysicalAddressAllocatorSimple allocator;
    GGTT ggtt(*gpu, &allocator, defaultMemoryBank);

    aubTbxStream.writeMemory(&ggtt, gfxAddress, &expectedValue, sizeof(expectedValue), defaultMemoryBank, DataTypeHintValues::TraceNotype, 4096);

    EXPECT_CALL(aubFileStream, memoryPoll(_, _, _)).Times(0);
    EXPECT_CALL(tbxStream, memoryPoll(::testing::SizeIs(1), expectedValue, compareMode)).Times(1);

    aubTbxStream.gttMemoryPoll(&ggtt, gfxAddress, expectedValue, compareMode);
}

TEST_F(AubTbxStreamTest, givenPausedAubStreamWhenWriteMemoryThenPendingWriteRetainedUntilResume) {
    AubTbxStream aubTbxStream(aubFileStream, tbxStream);

    PhysicalAddressAllocatorSimple allocator;
    PML4 ppgtt(*gpu, &allocator, MEMORY_BANK_SYSTEM);
    const uint64_t gfxAddress = 0x1000;
    uint8_t bytes[4096] = {};

    // While paused: AUB file skips PT writes, pendingWrite must not be cleared
    aubTbxStream.pauseAubFileStream(true);
    EXPECT_CALL(aubFileStream, writeDiscontiguousPages(::testing::An<const std::vector<PageEntryInfo> &>(), ::testing::_, ::testing::_)).Times(0);
    aubTbxStream.AubStream::writeMemory(&ppgtt, {gfxAddress, bytes, sizeof(bytes), MEMORY_BANK_SYSTEM, DataTypeHintValues::TraceNotype, 4096});

    auto *pdp = ppgtt.getChild(ppgtt.getIndex(gfxAddress));
    ASSERT_NE(nullptr, pdp);
    auto *pde = pdp->getChild(pdp->getIndex(gfxAddress));
    ASSERT_NE(nullptr, pde);
    auto *pte = pde->getChild(pde->getIndex(gfxAddress));
    ASSERT_NE(nullptr, pte);
    // All interior nodes and the leaf must remain pending while AUB is paused
    EXPECT_TRUE(pdp->isPendingWrite());
    EXPECT_TRUE(pde->isPendingWrite());
    EXPECT_TRUE(pte->isPendingWrite());

    // On resume: AUB file must receive the pending PT entries and pendingWrite must be cleared
    aubTbxStream.pauseAubFileStream(false);
    EXPECT_CALL(aubFileStream, writeDiscontiguousPages(::testing::An<const std::vector<PageEntryInfo> &>(), ::testing::_, ::testing::_)).Times(::testing::AtLeast(1));
    aubTbxStream.AubStream::writeMemory(&ppgtt, {gfxAddress, bytes, sizeof(bytes), MEMORY_BANK_SYSTEM, DataTypeHintValues::TraceNotype, 4096});

    EXPECT_FALSE(pdp->isPendingWrite());
    EXPECT_FALSE(pde->isPendingWrite());
    EXPECT_FALSE(pte->isPendingWrite());
}

// Records what a mocked AUB file stream receives, to check that a PS64 reservation precedes its PTEs.
struct Ps64AubFileStreamRecorder {
    explicit Ps64AubFileStreamRecorder(MockAubFileStream &aubFileStream) {
        ON_CALL(aubFileStream, reserveContiguousPages(_)).WillByDefault([this](const std::vector<uint64_t> &entries) {
            reservations.insert(reservations.end(), entries.begin(), entries.end());
            ptesWrittenBeforeReservation += pteEntries.size();
        });
        ON_CALL(aubFileStream, writeDiscontiguousPages(::testing::An<const std::vector<PageEntryInfo> &>(), _, _)).WillByDefault([this](const std::vector<PageEntryInfo> &entries, int addressSpace, int hint) {
            if (hint == DataTypeHintValues::TracePpgttLevel1) {
                pteEntries.insert(pteEntries.end(), entries.begin(), entries.end());
            }
        });
    }

    void clear() {
        reservations.clear();
        pteEntries.clear();
        ptesWrittenBeforeReservation = 0;
    }

    size_t countPs64Entries() const {
        return std::count_if(pteEntries.begin(), pteEntries.end(), [](const PageEntryInfo &entry) {
            return (entry.tableEntry & toBitValue(PpgttEntryBits::ps64Bit)) != 0;
        });
    }

    std::vector<uint64_t> reservations;
    std::vector<PageEntryInfo> pteEntries;
    size_t ptesWrittenBeforeReservation = 0;
};

struct AubStreamPausedPs64Test : public MockAubStreamFixture, public ::testing::Test {
    void SetUp() override {
        MockAubStreamFixture::SetUp();
        settingsBackup = std::make_unique<VariableBackup<Settings *>>(&globalSettings);
        globalSettings = settings.get();
        globalSettings->EnablePs64.set(true);
    }

    void TearDown() override {
        settingsBackup.reset();
        MockAubStreamFixture::TearDown();
    }

    void write(AubStream &stream, uint64_t gfxAddress, size_t size) {
        stream.writeMemory(&ppgtt, {gfxAddress, bytes.data(), size, MEMORY_BANK_SYSTEM, DataTypeHintValues::TraceNotype, Ps64::pageSize});
    }

    static constexpr uint64_t groupAddress = 0x10000;

    ::testing::NiceMock<MockAubFileStream> aubFileStream;
    Ps64AubFileStreamRecorder recorder{aubFileStream};
    PhysicalAddressAllocatorSimple allocator{1, aub_stream::GB, true};
    PML5 ppgtt{*gpu, &allocator, MEMORY_BANK_SYSTEM};
    std::vector<uint8_t> bytes = std::vector<uint8_t>(Ps64::groupSize);
    std::unique_ptr<Settings> settings = std::make_unique<Settings>();
    std::unique_ptr<VariableBackup<Settings *>> settingsBackup;
};

TEST_F(AubStreamPausedPs64Test, givenPs64GroupPlannedWhileAubFileIsPausedWhenOnePageIsWrittenAfterResumeThenAubGetsReservationBeforeWholeGroup) {
    ::testing::NiceMock<MockTbxStream> tbxStream;
    AubTbxStream aubTbxStream(aubFileStream, tbxStream);

    aubTbxStream.pauseAubFileStream(true);
    // TBX ignores reservations, so it may receive the one replayed for the AUB file again
    EXPECT_CALL(tbxStream, reserveContiguousPages(::testing::SizeIs(1))).Times(::testing::AtLeast(1));
    write(aubTbxStream, groupAddress, Ps64::groupSize);
    EXPECT_TRUE(recorder.reservations.empty());
    EXPECT_TRUE(recorder.pteEntries.empty());
    const uint64_t block = PageTableHelper::getPhysicalAddress(&ppgtt, groupAddress);

    aubTbxStream.pauseAubFileStream(false);
    write(aubTbxStream, groupAddress + 5 * Ps64::pageSize, Ps64::pageSize);
    EXPECT_EQ(std::vector<uint64_t>{block}, recorder.reservations);
    EXPECT_EQ(0u, recorder.ptesWrittenBeforeReservation);
    EXPECT_EQ(Ps64::groupEntries, recorder.pteEntries.size());
    EXPECT_EQ(Ps64::groupEntries, recorder.countPs64Entries());

    recorder.clear();
    write(aubTbxStream, groupAddress, Ps64::groupSize);
    EXPECT_TRUE(recorder.reservations.empty());
    EXPECT_TRUE(recorder.pteEntries.empty());
}

TEST_F(AubStreamPausedPs64Test, givenPs64GroupPlannedWhileAubFileIsPausedWhenWholeWindowIsWrittenAfterResumeThenAubGetsReservationBeforeWholeGroup) {
    ::testing::NiceMock<MockTbxShmStream> tbxShmStream(mode::aubFileAndShm);
    AubShmStream aubShmStream(aubFileStream, tbxShmStream);

    aubShmStream.pauseAubFileStream(true);
    // TBX ignores reservations, so it may receive the one replayed for the AUB file again
    EXPECT_CALL(tbxShmStream, reserveContiguousPages(::testing::SizeIs(1))).Times(::testing::AtLeast(1));
    write(aubShmStream, groupAddress, Ps64::groupSize);
    EXPECT_TRUE(recorder.reservations.empty());
    EXPECT_TRUE(recorder.pteEntries.empty());
    const uint64_t block = PageTableHelper::getPhysicalAddress(&ppgtt, groupAddress);

    aubShmStream.pauseAubFileStream(false);
    write(aubShmStream, groupAddress, Ps64::groupSize);
    EXPECT_EQ(std::vector<uint64_t>{block}, recorder.reservations);
    EXPECT_EQ(0u, recorder.ptesWrittenBeforeReservation);
    EXPECT_EQ(Ps64::groupEntries, recorder.pteEntries.size());
    EXPECT_EQ(Ps64::groupEntries, recorder.countPs64Entries());

    recorder.clear();
    write(aubShmStream, groupAddress, Ps64::groupSize);
    EXPECT_TRUE(recorder.reservations.empty());
    EXPECT_TRUE(recorder.pteEntries.empty());
}

using AubFileStreamMemoryPollTest = AubStreamTest;

TEST_F(AubFileStreamMemoryPollTest, givenAubFileStreamWhenMemoryPollIsCalledThenCorrectPacketIsWritten) {
    struct MockWriteAubFileStream : public AubFileStream {
        using AubFileStream::memoryPoll;

        std::vector<char> writtenData;

        void write(const char *buffer, std::streamsize size) override {
            writtenData.insert(writtenData.end(), buffer, buffer + size);
        }
    };

    MockWriteAubFileStream stream;

    uint64_t physicalAddress = 0x123456789ABCull;
    uint32_t expectedValue = 0xDEADBEEF;
    uint32_t compareMode = ComparisonValues::GreaterEqual;
    bool isLocalMemory = true;

    std::vector<PageInfo> entries = {{physicalAddress, sizeof(expectedValue), isLocalMemory, MEMORY_BANK_0}};

    stream.memoryPoll(entries, expectedValue, compareMode);

    ASSERT_GE(stream.writtenData.size(), sizeof(CmdServicesMemTraceMemoryPoll));

    auto *cmd = reinterpret_cast<CmdServicesMemTraceMemoryPoll *>(stream.writtenData.data());

    EXPECT_TRUE(cmd->matchesHeader());
    EXPECT_EQ(cmd->address, static_cast<uint32_t>(physicalAddress & 0xFFFFFFFF));
    EXPECT_EQ(cmd->addressHigh, static_cast<uint32_t>(physicalAddress >> 32));
    EXPECT_EQ(cmd->comparison, compareMode);
    EXPECT_EQ(cmd->dataSize, CmdServicesMemTraceMemoryPoll::DataSizeValues::Dword);
    EXPECT_EQ(cmd->tiling, CmdServicesMemTraceMemoryPoll::TilingValues::NoTiling);
    EXPECT_EQ(cmd->timeoutAction, CmdServicesMemTraceMemoryPoll::TimeoutActionValues::Abort);
    EXPECT_EQ(cmd->addressSpace, CmdServicesMemTraceMemoryWrite::AddressSpaceValues::TraceLocal);
    EXPECT_EQ(cmd->pollMaskLow, 0xFFFFFFFFu);
    EXPECT_EQ(cmd->pollMaskHigh, 0xFFFFFFFFu);
    EXPECT_EQ(cmd->dwordCount, (sizeof(CmdServicesMemTraceMemoryPoll) / sizeof(uint32_t)) - 1u);
    EXPECT_EQ(cmd->data[0], expectedValue);
}

TEST_F(AubFileStreamMemoryPollTest, givenSystemMemoryWhenMemoryPollIsCalledThenAddressSpaceIsNonLocal) {
    struct MockWriteAubFileStream : public AubFileStream {
        using AubFileStream::memoryPoll;

        std::vector<char> writtenData;

        void write(const char *buffer, std::streamsize size) override {
            writtenData.insert(writtenData.end(), buffer, buffer + size);
        }
    };

    MockWriteAubFileStream stream;

    uint64_t physicalAddress = 0x1000;
    uint32_t expectedValue = 0x12345678;
    uint32_t compareMode = ComparisonValues::Equal;
    bool isLocalMemory = false;

    std::vector<PageInfo> entries = {{physicalAddress, sizeof(expectedValue), isLocalMemory, MEMORY_BANK_SYSTEM}};

    stream.memoryPoll(entries, expectedValue, compareMode);

    auto *cmd = reinterpret_cast<CmdServicesMemTraceMemoryPoll *>(stream.writtenData.data());

    EXPECT_EQ(cmd->addressSpace, CmdServicesMemTraceMemoryWrite::AddressSpaceValues::TraceNonlocal);
    EXPECT_EQ(cmd->comparison, ComparisonValues::Equal);
}

TEST_F(AubFileStreamMemoryPollTest, givenDifferentCompareModesWhenMemoryPollIsCalledThenComparisonFieldIsSetCorrectly) {
    struct MockWriteAubFileStream : public AubFileStream {
        using AubFileStream::memoryPoll;

        std::vector<char> writtenData;

        void write(const char *buffer, std::streamsize size) override {
            writtenData.insert(writtenData.end(), buffer, buffer + size);
        }
    };

    const std::vector<uint32_t> compareModes = {
        ComparisonValues::Equal,
        ComparisonValues::NotEqual,
        ComparisonValues::Less,
        ComparisonValues::LessEqual,
        ComparisonValues::Greater,
        ComparisonValues::GreaterEqual};

    for (auto compareMode : compareModes) {
        MockWriteAubFileStream stream;

        std::vector<PageInfo> entries = {{0x1000, sizeof(uint32_t), false, MEMORY_BANK_SYSTEM}};

        stream.memoryPoll(entries, 0x12345678, compareMode);

        auto *cmd = reinterpret_cast<CmdServicesMemTraceMemoryPoll *>(stream.writtenData.data());

        EXPECT_EQ(cmd->comparison, compareMode) << "Failed for compareMode: " << compareMode;
    }
}

using AubFileStreamWritePagesTest = ::testing::Test;

struct MockWriteAubFileStream : public AubFileStream {
    using AubFileStream::writeContiguousPages;
    using AubFileStream::writeDiscontiguousPages;

    void write(const char *buffer, std::streamsize size) override {
        writtenData.insert(writtenData.end(), buffer, buffer + size);
    }

    std::vector<char> writtenData;
};

TEST_F(AubFileStreamWritePagesTest, givenSmallWriteWhenWriteContiguousPagesThenSingleCommandIsWritten) {
    MockWriteAubFileStream stream;

    const size_t writeSize = 64 * KB;
    std::vector<uint8_t> memory(writeSize, 0xAB);
    uint64_t physAddress = 0x100000;
    int addressSpace = CmdServicesMemTraceMemoryWrite::AddressSpaceValues::TraceLocal;
    int hint = DataTypeHintValues::TraceNotype;

    stream.writeContiguousPages(memory.data(), writeSize, physAddress, addressSpace, hint);

    auto headerSize = sizeof(CmdServicesMemTraceMemoryWrite) - sizeof(CmdServicesMemTraceMemoryWrite::data);
    auto alignedWriteSize = (writeSize + sizeof(uint32_t) - 1) & ~(sizeof(uint32_t) - 1);
    ASSERT_EQ(headerSize + alignedWriteSize, stream.writtenData.size());

    auto *cmd = reinterpret_cast<const CmdServicesMemTraceMemoryWrite *>(stream.writtenData.data());
    EXPECT_TRUE(cmd->matchesHeader());
    EXPECT_EQ(physAddress, cmd->address);
    EXPECT_EQ(writeSize, cmd->dataSizeInBytes);
    EXPECT_EQ(CmdServicesMemTraceMemoryWrite::AddressSpaceValues::TraceLocal, cmd->addressSpace);

    auto expectedDwordCount = static_cast<uint32_t>((headerSize + alignedWriteSize) / sizeof(uint32_t));
    EXPECT_EQ(expectedDwordCount - 1, cmd->dwordCount);

    auto *writtenPayload = reinterpret_cast<const uint8_t *>(stream.writtenData.data() + headerSize);
    EXPECT_EQ(0, memcmp(memory.data(), writtenPayload, writeSize));
}

TEST_F(AubFileStreamWritePagesTest, givenLargeWriteWhenWriteContiguousPagesThenDataIsSplitIntoMultipleCommands) {
    MockWriteAubFileStream stream;

    auto headerSize = sizeof(CmdServicesMemTraceMemoryWrite) - sizeof(CmdServicesMemTraceMemoryWrite::data);
    auto maxDwordCount = static_cast<uint32_t>(std::numeric_limits<uint16_t>::max());
    auto maxSingleChunkSize = static_cast<size_t>((maxDwordCount - (headerSize / sizeof(uint32_t))) * sizeof(uint32_t));
    ASSERT_GT(maxSingleChunkSize, 1u);

    const size_t writeSize = maxSingleChunkSize + 64;
    std::vector<uint8_t> memory(writeSize, 0);
    memory.front() = 0x11;
    memory[maxSingleChunkSize - 1] = 0x22;
    memory[maxSingleChunkSize] = 0x33;
    memory.back() = 0x44;

    uint64_t physAddress = 0x200000;
    int addressSpace = CmdServicesMemTraceMemoryWrite::AddressSpaceValues::TraceLocal;
    int hint = DataTypeHintValues::TraceNotype;

    stream.writeContiguousPages(memory.data(), writeSize, physAddress, addressSpace, hint);

    size_t offset = 0;
    size_t dataOffset = 0;
    uint64_t expectedPhysAddress = physAddress;
    size_t commandCount = 0;

    while (offset < stream.writtenData.size()) {
        ASSERT_LT(dataOffset, writeSize);
        auto *cmd = reinterpret_cast<const CmdServicesMemTraceMemoryWrite *>(stream.writtenData.data() + offset);
        ASSERT_TRUE(cmd->matchesHeader());

        auto packetDwords = static_cast<uint32_t>(cmd->dwordCount) + 1;
        auto packetSizeInBytes = static_cast<size_t>(packetDwords) * sizeof(uint32_t);
        ASSERT_GE(packetSizeInBytes, headerSize);
        auto payloadSizeAligned = packetSizeInBytes - headerSize;

        ASSERT_GE(payloadSizeAligned, cmd->dataSizeInBytes);
        EXPECT_LT(payloadSizeAligned - cmd->dataSizeInBytes, sizeof(uint32_t));
        EXPECT_GT(cmd->dataSizeInBytes, 0u);
        EXPECT_LE(cmd->dataSizeInBytes, writeSize - dataOffset);

        EXPECT_EQ(expectedPhysAddress, cmd->address);
        EXPECT_EQ(CmdServicesMemTraceMemoryWrite::AddressSpaceValues::TraceLocal, cmd->addressSpace);

        auto *writtenPayload = reinterpret_cast<const uint8_t *>(stream.writtenData.data() + offset + headerSize);
        EXPECT_EQ(0, memcmp(memory.data() + dataOffset, writtenPayload, cmd->dataSizeInBytes));

        bool isFinalChunk = (dataOffset + cmd->dataSizeInBytes) == writeSize;
        if (!isFinalChunk) {
            EXPECT_EQ(65534u, cmd->dwordCount);
            EXPECT_EQ(65535u, packetDwords);
        } else {
            EXPECT_LT(cmd->dwordCount, 65534u);
        }

        offset += headerSize + payloadSizeAligned;
        dataOffset += cmd->dataSizeInBytes;
        expectedPhysAddress += cmd->dataSizeInBytes;
        commandCount++;
    }

    EXPECT_GT(commandCount, 1u);
    EXPECT_EQ(writeSize, dataOffset);
    EXPECT_EQ(offset, stream.writtenData.size());
}

TEST_F(AubFileStreamWritePagesTest, givenLargeDiscontiguousEntriesWhenWriteDiscontiguousPagesThenFallbackToContiguousChunks) {
    MockWriteAubFileStream stream;

    auto headerSize = sizeof(CmdServicesMemTraceMemoryWrite) - sizeof(CmdServicesMemTraceMemoryWrite::data);
    auto maxDwordCount = static_cast<uint32_t>(std::numeric_limits<uint16_t>::max());
    auto maxSingleChunkSize = static_cast<size_t>((maxDwordCount - (headerSize / sizeof(uint32_t))) * sizeof(uint32_t));
    ASSERT_GT(maxSingleChunkSize, 1u);

    const size_t entrySize = maxSingleChunkSize + 64;
    std::vector<PageInfo> entries = {
        {0x200000, entrySize, true, MEMORY_BANK_0},
        {0xA00000, entrySize, true, MEMORY_BANK_0}};

    std::vector<uint8_t> memory(entrySize * entries.size(), 0);
    memory[0] = 0x11;
    memory[maxSingleChunkSize - 1] = 0x12;
    memory[maxSingleChunkSize] = 0x13;
    memory[entrySize - 1] = 0x14;

    auto secondEntryOffset = entrySize;
    memory[secondEntryOffset] = 0x21;
    memory[secondEntryOffset + maxSingleChunkSize - 1] = 0x22;
    memory[secondEntryOffset + maxSingleChunkSize] = 0x23;
    memory[secondEntryOffset + entrySize - 1] = 0x24;

    stream.writeDiscontiguousPages(memory.data(), memory.size(), entries, DataTypeHintValues::TraceNotype);

    size_t outputOffset = 0;
    size_t dataOffset = 0;
    size_t entryIndex = 0;
    size_t entryOffset = 0;
    size_t commandCount = 0;

    while (outputOffset < stream.writtenData.size()) {
        ASSERT_LT(entryIndex, entries.size());

        auto *cmd = reinterpret_cast<const CmdServicesMemTraceMemoryWrite *>(stream.writtenData.data() + outputOffset);
        ASSERT_TRUE(cmd->matchesHeader());

        auto packetDwords = static_cast<uint32_t>(cmd->dwordCount) + 1;
        auto packetSizeInBytes = static_cast<size_t>(packetDwords) * sizeof(uint32_t);
        ASSERT_GE(packetSizeInBytes, headerSize);
        auto payloadSizeAligned = packetSizeInBytes - headerSize;
        ASSERT_GE(payloadSizeAligned, cmd->dataSizeInBytes);
        EXPECT_LT(payloadSizeAligned - cmd->dataSizeInBytes, sizeof(uint32_t));
        EXPECT_GT(cmd->dataSizeInBytes, 0u);

        auto remainingInEntry = entries[entryIndex].size - entryOffset;
        EXPECT_LE(cmd->dataSizeInBytes, remainingInEntry);
        EXPECT_EQ(entries[entryIndex].physicalAddress + entryOffset, cmd->address);
        EXPECT_EQ(CmdServicesMemTraceMemoryWrite::AddressSpaceValues::TraceLocal, cmd->addressSpace);

        auto *writtenPayload = reinterpret_cast<const uint8_t *>(stream.writtenData.data() + outputOffset + headerSize);
        EXPECT_EQ(0, memcmp(memory.data() + dataOffset, writtenPayload, cmd->dataSizeInBytes));

        outputOffset += headerSize + payloadSizeAligned;
        dataOffset += cmd->dataSizeInBytes;
        entryOffset += cmd->dataSizeInBytes;
        commandCount++;

        if (entryOffset == entries[entryIndex].size) {
            entryOffset = 0;
            entryIndex++;
        }
    }

    EXPECT_GT(commandCount, 1u);
    EXPECT_EQ(entries.size(), entryIndex);
    EXPECT_EQ(memory.size(), dataOffset);
    EXPECT_EQ(stream.writtenData.size(), outputOffset);
}

TEST_F(AubFileStreamWritePagesTest, givenMixedSmallAndLargeEntriesWhenWriteDiscontiguousPagesThenStateIsResetAroundContiguousFallback) {
    MockWriteAubFileStream stream;

    constexpr size_t smallEntrySize = 4 * KB;
    auto contiguousHeaderSize = sizeof(CmdServicesMemTraceMemoryWrite) - sizeof(CmdServicesMemTraceMemoryWrite::data);
    auto maxDwordCount = static_cast<uint32_t>(std::numeric_limits<uint16_t>::max());
    auto maxSingleChunkSize = static_cast<size_t>((maxDwordCount - (contiguousHeaderSize / sizeof(uint32_t))) * sizeof(uint32_t));
    ASSERT_GT(maxSingleChunkSize, 1u);

    const size_t largeEntrySize = maxSingleChunkSize + 64;
    std::vector<PageInfo> entries = {
        {0x200000, smallEntrySize, true, MEMORY_BANK_0},
        {0x400000, largeEntrySize, true, MEMORY_BANK_0},
        {0xA00000, smallEntrySize, true, MEMORY_BANK_0}};

    std::vector<uint8_t> memory(smallEntrySize + largeEntrySize + smallEntrySize, 0);
    memory[0] = 0x31;
    memory[smallEntrySize - 1] = 0x32;

    auto largeEntryOffset = smallEntrySize;
    memory[largeEntryOffset] = 0x41;
    memory[largeEntryOffset + maxSingleChunkSize - 1] = 0x42;
    memory[largeEntryOffset + maxSingleChunkSize] = 0x43;
    memory[largeEntryOffset + largeEntrySize - 1] = 0x44;

    auto thirdEntryOffset = smallEntrySize + largeEntrySize;
    memory[thirdEntryOffset] = 0x51;
    memory[thirdEntryOffset + smallEntrySize - 1] = 0x52;

    stream.writeDiscontiguousPages(memory.data(), memory.size(), entries, DataTypeHintValues::TraceNotype);

    auto discontiguousHeaderSize = sizeof(CmdServicesMemTraceMemoryWriteDiscontiguous) - sizeof(CmdServicesMemTraceMemoryWriteDiscontiguous::data);

    size_t outputOffset = 0;

    auto *firstDiscontiguousCmd = reinterpret_cast<const CmdServicesMemTraceMemoryWriteDiscontiguous *>(stream.writtenData.data() + outputOffset);
    ASSERT_TRUE(firstDiscontiguousCmd->matchesHeader());
    EXPECT_EQ(1u, firstDiscontiguousCmd->numberOfAddressDataPairs);
    EXPECT_EQ(entries[0].physicalAddress, firstDiscontiguousCmd->Dword_2_To_190[0].address);
    EXPECT_EQ(entries[0].size, firstDiscontiguousCmd->Dword_2_To_190[0].dataSizeInBytes);

    auto *firstPayload = reinterpret_cast<const uint8_t *>(stream.writtenData.data() + outputOffset + discontiguousHeaderSize);
    EXPECT_EQ(0, memcmp(memory.data(), firstPayload, entries[0].size));
    outputOffset += discontiguousHeaderSize + entries[0].size;

    size_t largeDataOffset = entries[0].size;
    uint64_t expectedLargePhysicalAddress = entries[1].physicalAddress;
    size_t remainingLargeSize = entries[1].size;
    size_t contiguousCommandCount = 0;

    while (remainingLargeSize > 0) {
        ASSERT_LT(outputOffset, stream.writtenData.size());

        auto *contiguousCmd = reinterpret_cast<const CmdServicesMemTraceMemoryWrite *>(stream.writtenData.data() + outputOffset);
        ASSERT_TRUE(contiguousCmd->matchesHeader());

        auto packetDwords = static_cast<uint32_t>(contiguousCmd->dwordCount) + 1;
        auto packetSizeInBytes = static_cast<size_t>(packetDwords) * sizeof(uint32_t);
        ASSERT_GE(packetSizeInBytes, contiguousHeaderSize);
        auto payloadSizeAligned = packetSizeInBytes - contiguousHeaderSize;
        ASSERT_GE(payloadSizeAligned, contiguousCmd->dataSizeInBytes);
        EXPECT_LT(payloadSizeAligned - contiguousCmd->dataSizeInBytes, sizeof(uint32_t));
        EXPECT_GT(contiguousCmd->dataSizeInBytes, 0u);
        EXPECT_LE(contiguousCmd->dataSizeInBytes, remainingLargeSize);

        EXPECT_EQ(expectedLargePhysicalAddress, contiguousCmd->address);
        EXPECT_EQ(CmdServicesMemTraceMemoryWrite::AddressSpaceValues::TraceLocal, contiguousCmd->addressSpace);

        auto *contiguousPayload = reinterpret_cast<const uint8_t *>(stream.writtenData.data() + outputOffset + contiguousHeaderSize);
        EXPECT_EQ(0, memcmp(memory.data() + largeDataOffset, contiguousPayload, contiguousCmd->dataSizeInBytes));

        bool isFinalLargeChunk = contiguousCmd->dataSizeInBytes == remainingLargeSize;
        if (!isFinalLargeChunk) {
            EXPECT_EQ(65534u, contiguousCmd->dwordCount);
            EXPECT_EQ(65535u, packetDwords);
        }

        outputOffset += contiguousHeaderSize + payloadSizeAligned;
        largeDataOffset += contiguousCmd->dataSizeInBytes;
        expectedLargePhysicalAddress += contiguousCmd->dataSizeInBytes;
        remainingLargeSize -= contiguousCmd->dataSizeInBytes;
        contiguousCommandCount++;
    }

    EXPECT_GT(contiguousCommandCount, 1u);

    ASSERT_LT(outputOffset, stream.writtenData.size());
    auto *secondDiscontiguousCmd = reinterpret_cast<const CmdServicesMemTraceMemoryWriteDiscontiguous *>(stream.writtenData.data() + outputOffset);
    ASSERT_TRUE(secondDiscontiguousCmd->matchesHeader());
    EXPECT_EQ(1u, secondDiscontiguousCmd->numberOfAddressDataPairs);
    EXPECT_EQ(entries[2].physicalAddress, secondDiscontiguousCmd->Dword_2_To_190[0].address);
    EXPECT_EQ(entries[2].size, secondDiscontiguousCmd->Dword_2_To_190[0].dataSizeInBytes);

    auto finalPayloadOffset = entries[0].size + entries[1].size;
    auto *secondPayload = reinterpret_cast<const uint8_t *>(stream.writtenData.data() + outputOffset + discontiguousHeaderSize);
    EXPECT_EQ(0, memcmp(memory.data() + finalPayloadOffset, secondPayload, entries[2].size));

    outputOffset += discontiguousHeaderSize + entries[2].size;
    EXPECT_EQ(stream.writtenData.size(), outputOffset);
}

TEST_F(AubFileStreamWritePagesTest, givenSmallAlignedDiscontiguousEntriesWhenWriteDiscontiguousPagesThenSingleDiscontiguousCommandIsWritten) {
    MockWriteAubFileStream stream;

    std::vector<PageInfo> entries = {
        {0x200000, 4096, true, MEMORY_BANK_0},
        {0x300000, 4096, true, MEMORY_BANK_0}};
    std::vector<uint8_t> memory(8192, 0xCD);

    stream.writeDiscontiguousPages(memory.data(), memory.size(), entries, DataTypeHintValues::TraceNotype);

    auto headerSize = sizeof(CmdServicesMemTraceMemoryWriteDiscontiguous) - sizeof(CmdServicesMemTraceMemoryWriteDiscontiguous::data);
    ASSERT_EQ(headerSize + memory.size(), stream.writtenData.size());

    auto *cmd = reinterpret_cast<const CmdServicesMemTraceMemoryWriteDiscontiguous *>(stream.writtenData.data());
    EXPECT_TRUE(cmd->matchesHeader());
    EXPECT_EQ(2u, cmd->numberOfAddressDataPairs);
    EXPECT_EQ(entries[0].physicalAddress, cmd->Dword_2_To_190[0].address);
    EXPECT_EQ(entries[0].size, cmd->Dword_2_To_190[0].dataSizeInBytes);
    EXPECT_EQ(entries[1].physicalAddress, cmd->Dword_2_To_190[1].address);
    EXPECT_EQ(entries[1].size, cmd->Dword_2_To_190[1].dataSizeInBytes);

    auto *writtenPayload = reinterpret_cast<const uint8_t *>(stream.writtenData.data() + headerSize);
    EXPECT_EQ(0, memcmp(memory.data(), writtenPayload, memory.size()));
}

TEST_F(AubStreamTest, givenStreamWithoutTimeoutSupportWhenPollingRegisterWithTimeoutThenRegisterPollIsCalledAndTrueIsReturned) {
    constexpr uint32_t registerOffset = 0x2234;
    constexpr uint32_t mask = 0x100;

    EXPECT_CALL(stream, registerPoll(registerOffset, mask, mask, false, CmdServicesMemTraceRegisterPoll::TimeoutActionValues::Abort)).Times(1);

    EXPECT_TRUE(stream.registerPollWithTimeout(registerOffset, mask, mask, false, CmdServicesMemTraceRegisterPoll::TimeoutActionValues::Abort, 0u));
}

TEST_F(AubStreamTest, givenGgttWhenMemoryPollWithTimeoutIsCalledThenMemoryPollIsCalledWithCorrectParamsAndTrueIsReturned) {
    uint64_t gfxAddress = 0x1000;
    uint32_t expectedValue = 0x12345678;
    uint32_t compareMode = ComparisonValues::Equal;

    PhysicalAddressAllocatorSimple allocator;
    GGTT ggtt(*gpu, &allocator, defaultMemoryBank);

    stream.writeMemory(&ggtt, gfxAddress, &expectedValue, sizeof(expectedValue), defaultMemoryBank, DataTypeHintValues::TraceNotype, 4096);

    EXPECT_CALL(stream, memoryPoll(::testing::SizeIs(1), expectedValue, compareMode)).Times(1);

    EXPECT_TRUE(stream.AubStream::gttMemoryPollWithTimeout(&ggtt, gfxAddress, expectedValue, compareMode, 0u));
}

TEST(AubStream, givenNoPollTimeoutWhenCheckingPollTimeoutThenItNeverExpires) {
    struct PollTimeoutAubStream : public MockAubStreamBase {
        using AubStream::hasPollTimedOut;
    };
    const auto startTime = std::chrono::steady_clock::now() - std::chrono::hours(1);

    EXPECT_FALSE(PollTimeoutAubStream::hasPollTimedOut(startTime, AubStream::noPollTimeout));
    EXPECT_TRUE(PollTimeoutAubStream::hasPollTimedOut(startTime, 0u));
}
