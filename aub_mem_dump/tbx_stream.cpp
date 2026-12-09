/*
 * Copyright (C) 2022-2026 Intel Corporation
 *
 * SPDX-License-Identifier: MIT
 *
 */

#include "tbx_stream.h"
#include "tbx_sockets.h"
#include "options.h"
#include "aub_mem_dump/misc_helpers.h"
#include "aub_mem_dump/settings.h"
#include "aubstream/hint_values.h"

#include <cassert>

namespace aub_stream {

TbxStream::~TbxStream() {
    if (socket && ownsSocket) {
        socket->close();
        delete socket;
    }
}

void TbxStream::addComment(const char *message) {
    log << message;
}

void TbxStream::expectMemoryTable(const void *memory, size_t size, const std::vector<PageInfo> &writeInfoTable, uint32_t compareOperation) {
}

void TbxStream::declareContextForDumping(uint32_t handleDumpContext, PageTable *pageTable) {
}

void TbxStream::dumpBufferBIN(PageTableType gttType, uint64_t gfxAddress, size_t size, uint32_t handleDumpContext) {
}

void TbxStream::dumpSurface(PageTableType gttType, const SurfaceInfo &surfaceInfo, uint32_t handleDumpContext) {
}

void TbxStream::reserveContiguousPages(const std::vector<uint64_t> &entries) {
}

bool TbxStream::init(int stepping, const GpuDescriptor &gpu) {
    socket = TbxSockets::create();
    assert(socket != nullptr);
    return socket->init(tbxServerIp, tbxServerPort, tbxFrontdoorMode);
}

void TbxStream::readContiguousPages(void *memory, size_t size, uint64_t physAddress, int addressSpace, int hint) {
    bool isLocalMemory = addressSpace == AddressSpaceValues::TraceLocal;
    socket->readMemory(physAddress, memory, size, isLocalMemory);
}

void TbxStream::readDiscontiguousPages(void *memory, size_t size, const std::vector<PageInfo> &writeInfoTable) {
    constexpr size_t maxReadSize = 2 * 1024 * 1024;

    auto nextPage = writeInfoTable.cbegin();
    const auto pagesEnd = writeInfoTable.cend();
    while (nextPage != pagesEnd) {
        const auto &firstPage = *nextPage;
        ++nextPage;
        size_t readSize = firstPage.size;
        while (nextPage != pagesEnd &&
               nextPage->isLocalMemory == firstPage.isLocalMemory &&
               nextPage->memoryBank == firstPage.memoryBank &&
               nextPage->physicalAddress >= firstPage.physicalAddress &&
               nextPage->physicalAddress - firstPage.physicalAddress == readSize &&
               readSize <= maxReadSize && nextPage->size <= maxReadSize - readSize) {
            readSize += nextPage->size;
            ++nextPage;
        }
        socket->readMemory(firstPage.physicalAddress, memory, readSize, firstPage.isLocalMemory);
        memory = ptrOffset(memory, readSize);
    }
}

void TbxStream::memoryPoll(const std::vector<PageInfo> &entries, uint32_t value, uint32_t compareMode) {
    TbxStream::memoryPollWithTimeout(entries, value, compareMode, noPollTimeout);
}

bool TbxStream::memoryPollWithTimeout(const std::vector<PageInfo> &entries, uint32_t value, uint32_t compareMode, uint32_t timeoutMs) {
    assert(entries.size() == 1);
    const auto startTime = std::chrono::steady_clock::now();
    bool matches = false;

    do {
        uint32_t readValue = 0;
        auto status = socket->readMemory(entries[0].physicalAddress, &readValue, sizeof(readValue), entries[0].isLocalMemory);
        if (!status) {
            return false;
        }

        matches = compareMemory(readValue, value, compareMode);
        if (!matches && hasPollTimedOut(startTime, timeoutMs)) {
            return false;
        }
    } while (!matches);
    return true;
}

void TbxStream::registerPoll(uint32_t registerOffset, uint32_t mask, uint32_t desiredValue, bool pollNotEqual, uint32_t timeoutAction) {
    TbxStream::registerPollWithTimeout(registerOffset, mask, desiredValue, pollNotEqual, timeoutAction, noPollTimeout);
}

bool TbxStream::registerPollWithTimeout(uint32_t registerOffset, uint32_t mask, uint32_t desiredValue, bool pollNotEqual, uint32_t timeoutAction, uint32_t timeoutMs) {
    const auto startTime = std::chrono::steady_clock::now();
    bool matches = false;
    do {
        uint32_t value = 0;
        auto status = socket->readMMIO(registerOffset, &value);

        if (!status) {
            return false;
        }

        matches = ((value & mask) == desiredValue);
        if (value & 1) {
            break;
        }

        PRINT_LOG_VERBOSE(" EXECLIST_STATUS = %d \n", value);

        if (matches == pollNotEqual && hasPollTimedOut(startTime, timeoutMs)) {
            return false;
        }
    } while (matches == pollNotEqual);
    return true;
}

void TbxStream::writeMMIO(uint32_t offset, uint32_t value, uint32_t mask) {
    log << "MMIO: " << std::hex << std::showbase << offset
        << "   =: " << std::hex << std::showbase << value;

    if (mask != 0xFFFFFFFF) {
        uint32_t currentValue = readMMIO(offset);
        value = (currentValue & ~mask) | (value & mask);
        log << " (masked from " << std::hex << std::showbase << currentValue << ")";
    }
    socket->writeMMIO(offset, value);
}

void TbxStream::writePCICFG(uint32_t offset, uint32_t value) {
    socket->writePCICFG(0, 2, 0, offset, value);
}
uint32_t TbxStream::readPCICFG(uint32_t offset) {
    uint32_t value;
    socket->readPCICFG(0, 2, 0, offset, &value);
    return value;
}

uint32_t TbxStream::readMMIO(uint32_t offset) {
    uint32_t value = 0;
    socket->readMMIO(offset, &value);
    return value;
}

void TbxStream::writeContiguousPages(const void *memory, size_t size, uint64_t physAddress, int addressSpace, int hint) {
    bool isLocalMemory = addressSpace == AddressSpaceValues::TraceLocal;
    socket->writeMemory(physAddress, memory, size, isLocalMemory);
}

void TbxStream::writeDiscontiguousPages(const void *memory, size_t size, const std::vector<PageInfo> &writeInfoTable, int hint) {
    for (auto &entry : writeInfoTable) {
        socket->writeMemory(entry.physicalAddress, memory, entry.size, entry.isLocalMemory);
        memory = entry.size + (uint8_t *)memory;
    }
}

void TbxStream::writeDiscontiguousPages(const std::vector<PageEntryInfo> &writeInfoTable, int addressSpace, int hint) {
    if (addressSpace == AddressSpaceValues::TraceGttEntry) {

        for (auto &entry : writeInfoTable) {
            socket->writeGTT(uint32_t(entry.physicalAddress), entry.tableEntry);
        }
    } else {
        bool isLocalMemory = addressSpace == AddressSpaceValues::TraceLocal;
        for (auto &entry : writeInfoTable) {
            socket->writeMemory(entry.physicalAddress, &entry.tableEntry, sizeof(entry.tableEntry), isLocalMemory);
        }
    }
}

void TbxStream::writeGttPages(GGTT *ggtt, const std::vector<PageEntryInfo> &writeInfoTable) {
    writeDiscontiguousPages(writeInfoTable, AddressSpaceValues::TraceGttEntry, DataTypeHintValues::TraceNotype);
}

} // namespace aub_stream
