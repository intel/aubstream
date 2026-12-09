/*
 * Copyright (C) 2022-2026 Intel Corporation
 *
 * SPDX-License-Identifier: MIT
 *
 */

#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <limits>
#include <vector>
#include <algorithm>
#include <mutex>

#include "aub_mem_dump/page_table.h"
#include "aub_mem_dump/page_table_walker.h"
#include "aub_services.h"
#include "aubstream/aubstream.h"
#include "aubstream/allocation_params.h"
#include "aubstream/stepping_values.h"

namespace aub_stream {

struct GpuDescriptor;
using MMIOPair = std::pair<uint32_t, uint32_t>;
using MMIOList = std::vector<MMIOPair>;

using AddressSpaceValues = CmdServicesMemTraceMemoryWrite::AddressSpaceValues;

enum class CoreFamily : uint32_t;
struct AubStream {

    enum PageTableType {
        PAGE_TABLE_GGTT = 0,
        PAGE_TABLE_PPGTT = 1,
    };

    static constexpr uint32_t noPollTimeout = std::numeric_limits<uint32_t>::max();

    void expectMemory(GGTT *ggtt, uint64_t gfxAddress, const void *memory, size_t size, uint32_t compareOperation);
    void expectMemory(PageTable *ppgtt, uint64_t gfxAddress, const void *memory, size_t size, uint32_t compareOperation);

    virtual void gttMemoryPoll(GGTT *ggtt, uint64_t gfxAddress, uint32_t value, uint32_t compareMode);
    virtual bool gttMemoryPollWithTimeout(GGTT *ggtt, uint64_t gfxAddress, uint32_t value, uint32_t compareMode, uint32_t timeoutMs);

    void readMemory(PageTable *ppgtt, uint64_t gfxAddress, void *memory, size_t size, uint32_t memoryBanks, size_t pageSize);
    void readMemory(GGTT *gtt, uint64_t gfxAddress, void *memory, size_t size, uint32_t memoryBanks, size_t pageSize);

    std::vector<PageInfo> writeMemory(GGTT *ggtt, uint64_t gfxAddress, const void *memory, size_t size, uint32_t memoryBanks, int hint, size_t pageSize = 4096);
    std::vector<PageInfo> writeMemory(PageTable *ppgtt, const AllocationParams &allocationParams);

    virtual bool mapGpuVa(PageTable *ppgtt, AllocationParams allocationParams, uint64_t physicalAddress);

    virtual void freeMemory(PageTable *ppgtt, uint64_t gfxAddress, size_t size);
    virtual void unmapGpuVa(PageTable *ppgtt, uint64_t gfxAddress, size_t size);

    void cloneMemory(PageTable *ppgtt, const std::vector<PageInfo> &entries, const AllocationParams &allocationParams);

    void writeMemoryAndClonePageTables(PageTable *ppgtt, PageTable *ppgttForCloning[], uint32_t ppggtForCloningCount,
                                       uint64_t gfxAddress, const void *memory, size_t size, uint32_t memoryBanks, int hint, size_t pageSize = 4096);

    virtual void writePhysicalMemoryPages(const void *memory, size_t size, const std::vector<PageInfo> entries, int hint);

    virtual void addComment(const char *message) = 0;
    virtual bool init(int steppingValue, const GpuDescriptor &gpu) = 0;
    virtual void registerPoll(uint32_t registerOffset, uint32_t mask, uint32_t desiredValue, bool pollNotEqual, uint32_t timeoutAction) = 0;
    virtual bool registerPollWithTimeout(uint32_t registerOffset, uint32_t mask, uint32_t desiredValue, bool pollNotEqual, uint32_t timeoutAction, uint32_t timeoutMs) {
        registerPoll(registerOffset, mask, desiredValue, pollNotEqual, timeoutAction);
        return true;
    }
    virtual void writeMMIO(uint32_t offset, uint32_t value, uint32_t mask = 0xffffffff) = 0;
    virtual void writePCICFG(uint32_t offset, uint32_t value) = 0;
    virtual uint32_t readPCICFG(uint32_t offset) = 0;
    virtual uint32_t readMMIO(uint32_t offset) = 0;
    virtual void declareContextForDumping(uint32_t handleDumpContext, PageTable *pageTable) = 0;
    virtual void dumpBufferBIN(PageTableType gttType, uint64_t gfxAddress, size_t size, uint32_t handleDumpContext) = 0;
    virtual void dumpSurface(PageTableType gttType, const SurfaceInfo &surfaceInfo, uint32_t handleDumpContext) = 0;

    virtual uint32_t getStreamMode() const = 0;
    virtual bool arePageTableWritesFullyCommitted() const { return true; }

    std::unique_lock<std::mutex> obtainPpgttLock() {
        return std::unique_lock<std::mutex>(ppgttMutex);
    }

    virtual ~AubStream() = default;
    AubStream() = default;
    AubStream(const AubStream &) = delete;
    AubStream &operator=(const AubStream &) = delete;

  protected:
    void removePageTableEntries(PageTable *ppgtt, uint64_t gfxAddress, size_t size, bool releasePhysicalMemory);
    void writePages(const PageTableWalker &pageWalker, const void *memory, size_t size, int hint, bool pageTablesInLocalMemory,
                    uint32_t numAddressBits);
    void writePageWalkEntries(const PageTableWalker &pageWalker, bool pageTablesInLocalMemory, uint32_t numAddressBits);
    void writePpgttLevel2(const std::vector<PageEntryInfo> &pageWalkEntry, bool pageTablesInLocalMemory, uint32_t numAddressBits);
    void writePpgttLevel1(const std::vector<PageEntryInfo> &pageWalkEntry, bool pageTablesInLocalMemory, uint32_t numAddressBits);
    virtual void writeGttPages(GGTT *ggtt, const std::vector<PageEntryInfo> &writeInfoTable) = 0;
    virtual void expectMemoryTable(const void *memory, size_t size, const std::vector<PageInfo> &writeInfoTable, uint32_t compareOperation) = 0;
    virtual void reserveContiguousPages(const std::vector<uint64_t> &entries) = 0;
    virtual void readDiscontiguousPages(void *memory, size_t size, const std::vector<PageInfo> &writeInfoTable) = 0;
    virtual void writeContiguousPages(const void *memory, size_t size, uint64_t physAddress, int addressSpace, int hint) = 0;
    virtual void writeDiscontiguousPages(const void *memory, size_t size, const std::vector<PageInfo> &writeInfoTable, int hint) = 0;
    virtual void writeDiscontiguousPages(const std::vector<PageEntryInfo> &writeInfoTable, int addressSpace, int hint) = 0;
    virtual void memoryPoll(const std::vector<PageInfo> &entries, uint32_t value, uint32_t compareMode) = 0;
    virtual bool memoryPollWithTimeout(const std::vector<PageInfo> &entries, uint32_t value, uint32_t compareMode, uint32_t timeoutMs) {
        memoryPoll(entries, value, compareMode);
        return true;
    }
    static bool hasPollTimedOut(std::chrono::steady_clock::time_point startTime, uint32_t timeoutMs);

    bool compareMemory(uint32_t readValue, uint32_t expectedValue, uint32_t compareOperation);
    std::atomic<bool> dumpBinSupported = false;
    std::atomic<bool> dumpSurfaceSupported = false;
    std::mutex ppgttMutex{};
};

inline bool IsAnyTbxShmMode(uint32_t m) {
    return m == aub_stream::mode::tbxShm || m == aub_stream::mode::tbxShm3 || m == aub_stream::mode::tbxShm4;
}

inline bool IsAnyTbxMode(uint32_t m) {
    return m == aub_stream::mode::tbx || m == aub_stream::mode::aubFileAndTbx || IsAnyTbxShmMode(m);
}

inline bool IsAnyAubFileMode(uint32_t m) {
    return m == aub_stream::mode::aubFile || m == aub_stream::mode::aubFileAndTbx || m == aub_stream::mode::aubFileAndShm || m == aub_stream::mode::aubFileAndShm4;
}

} // namespace aub_stream
