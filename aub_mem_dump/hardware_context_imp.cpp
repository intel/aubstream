/*
 * Copyright (C) 2022-2026 Intel Corporation
 *
 * SPDX-License-Identifier: MIT
 *
 */

#include "aub_mem_dump/aub_manager_imp.h"
#include "aub_mem_dump/aub_stream.h"
#include "aub_mem_dump/command_streamer_helper.h"
#include "aub_mem_dump/gpu.h"
#include "aub_mem_dump/hardware_context_imp.h"
#include "aub_mem_dump/page_table.h"
#include "aub_mem_dump/settings.h"
#include <atomic>
#include <vector>
#include <inttypes.h>
#include <chrono>
#include <thread>

namespace aub_stream {

std::atomic<uint32_t> HardwareContextImp::globalContextId = 0;

HardwareContextImp::HardwareContextImp(uint32_t deviceIndex, AubStream &aubStream, const CommandStreamerHelper &traits, GGTT &ggttIN, PageTable &ppgttIN, ContextGroup *contextGroupIn, uint32_t flags, uint32_t priorityIn)
    : stream(aubStream),
      csTraits(traits),
      deviceIndex(deviceIndex),
      ggtt(ggttIN),
      ppgtt(ppgttIN),
      ggttRing(-1),
      ringData(-1),
      pRingData(nullptr),
      ggttLRCA(-1),
      ggttGlobalHWSP(-1),
      pLRCA(nullptr),
      ringTail(0),
      ringSize(16384u),
      flags(flags),
      ggttContextFence(0),
      contextFenceValue(0),
      contextGroup(contextGroupIn) {

    constexpr uint32_t contextGroupBit = hardwareContextFlags::contextGroup;
    this->priority = priorityIn;

    PRINT_LOG_INFO("New context created, ContextID = %" PRIu32 ", engine = %s, type = %" PRIu32 "\n", contextId, csTraits.name.c_str(), csTraits.engineType);

    if (flags & hardwareContextFlags::highPriority) {
        priority = priorityHigh;
        this->flags = flags & (~hardwareContextFlags::highPriority); // unset
    } else if (flags & hardwareContextFlags::lowPriority) {
        priority = priorityLow;
        this->flags = flags & (~hardwareContextFlags::lowPriority); // unset
    }

    if (flags & contextGroupBit) {

        assert(contextGroup->contextGroupCounter < static_cast<uint32_t>(contextGroup->contexts.size()));

        this->contextGroupId = contextGroup->contextGroupCounter;

        contextGroup->contextGroupCounter++;

        this->flags = flags & (~contextGroupBit); // unset
    }

    if (flags & hardwareContextFlags::runAlone) {
        runAlone = true;
        this->flags = flags & (~hardwareContextFlags::runAlone); // unset
    }
}

HardwareContextImp::~HardwareContextImp() {
    HardwareContextImp::release();
}

void HardwareContextImp::initialize() {
    if (pLRCA) {
        return;
    }

    auto mmioEngine = csTraits.mmioEngine;
    auto &allocator = ggtt.gfxAddressAllocator;
    size_t pageSize = csTraits.isMemorySupported(ggtt.getMemoryBank(), 65536u)
                          ? 65536u
                          : 4096u;
    auto alignment = static_cast<uint32_t>(pageSize);

    csTraits.initializeEngineMMIO(stream);

    const size_t sizeHWSP = 4096;

    auto ggttLock = ggtt.obtainUniqueLock();
    csTraits.gpu->invalidateRequestedTlbs(stream);

    // Initialize global HWSP, one per engine (HWS_PGA keeps pointing at it after a context is released)
    auto globalHWSP = ggtt.globalHWSPs.find(mmioEngine);
    if (globalHWSP == ggtt.globalHWSPs.end()) {
        globalHWSP = ggtt.globalHWSPs.emplace(mmioEngine, allocator.alignedAlloc(sizeHWSP, alignment)).first;
    }
    ggttGlobalHWSP = globalHWSP->second;

    // Map it on every initialize, a reopened AUB file needs the mapping too
    stream.writeMemory(
        &ggtt,
        ggttGlobalHWSP,
        nullptr,
        sizeHWSP,
        ggtt.getMemoryBank(),
        DataTypeHintValues::TraceNotype,
        pageSize);

    ggttContextFence = allocator.alignedAlloc(sizeHWSP, alignment);

    stream.writeMemory(
        &ggtt,
        ggttContextFence,
        &contextFenceValue,
        sizeof(contextFenceValue),
        ggtt.getMemoryBank(),
        DataTypeHintValues::TraceNotype,
        pageSize);

    stream.writeMMIO(mmioEngine + 0x2080, ggttGlobalHWSP);

    // Initialize ring buffer
    ggttRing = allocator.alignedAlloc(ringSize, alignment);
    stream.writeMemory(
        &ggtt,
        ggttRing,
        nullptr,
        ringSize,
        ggtt.getMemoryBank(),
        DataTypeHintValues::TraceNotype,
        pageSize);

    // Initialize LRCA
    auto sizeLRCA = csTraits.sizeLRCA;

    pLRCA = new uint8_t[sizeLRCA];
    auto ringCtrl = static_cast<uint32_t>((ringSize - 0x1000) | 1);
    uint32_t additionalBits = flags;
    if (runAlone) {
        additionalBits = 0x800080; // RunAlone context
    }
    csTraits.initialize(pLRCA, &ppgtt, additionalBits);
    csTraits.setRingHead(pLRCA, 0x0000);
    csTraits.setRingTail(pLRCA, 0x0000);
    csTraits.setRingBase(pLRCA, ggttRing);
    csTraits.setRingCtrl(pLRCA, ringCtrl);
    csTraits.initializeContextEnvironment(stream, *this);

    ggttLRCA = allocator.alignedAlloc(sizeLRCA, alignment);

    if (csTraits.isRingDataEnabled()) {
        const size_t sizeRingData = 4096;
        ringData = allocator.alignedAlloc(sizeRingData, alignment);
        pRingData = new uint8_t[sizeRingData];

        csTraits.initializeRingData(pLRCA, pRingData, ringData, sizeRingData, ggttRing, ringCtrl);

        stream.writeMemory(
            &ggtt,
            ringData,
            pRingData,
            sizeRingData,
            ggtt.getMemoryBank(),
            csTraits.getHintForInRingCtx(),
            pageSize);
    }

    stream.writeMemory(
        &ggtt,
        ggttLRCA,
        pLRCA,
        sizeLRCA,
        ggtt.getMemoryBank(),
        csTraits.aubHintLRCA,
        pageSize);

    stream.declareContextForDumping(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(this)), &ppgtt);

    if (this->contextGroupId != std::numeric_limits<uint32_t>::max()) {

        assert(contextGroup->contexts[this->contextGroupId] == nullptr);

        contextGroup->contexts[this->contextGroupId] = this;
    }
}

void HardwareContextImp::release() {
    if (pLRCA) {
        // Return per-context GGTT ranges so the next context reuses them and their page tables
        auto &allocator = ggtt.gfxAddressAllocator;
        allocator.alignedFree(ggttContextFence);
        allocator.alignedFree(ggttRing);
        allocator.alignedFree(ggttLRCA);
        if (pRingData) {
            allocator.alignedFree(ringData);
        }
    }

    delete[] pLRCA;
    pLRCA = nullptr;

    delete[] pRingData;
    pRingData = nullptr;
    if (this->contextGroupId != std::numeric_limits<uint32_t>::max()) {
        contextGroup->contexts[this->contextGroupId] = nullptr;

        if (this->contextGroupId == 0) {
            for (uint32_t i = 0; i < contextGroup->contexts.size(); i++) {
                if (contextGroup->contexts[i]) {
                    contextGroup->contexts[i]->contextGroupId = -1;
                    contextGroup->contexts[i] = nullptr;
                }
            }
            contextGroup->contextGroupCounter = 0;
        }
    }
}

void HardwareContextImp::pollForCompletion() {
    if (csTraits.memoryBasedPollForCompletion()) {
        stream.gttMemoryPoll(&ggtt, ggttContextFence, contextFenceValue, CmdServicesMemTraceMemoryPoll::ComparisonValues::GreaterEqual);
    } else {
        csTraits.pollForCompletion(stream);
    }
}

bool HardwareContextImp::pollForCompletionWithTimeout(uint32_t timeoutMs) {
    if (csTraits.memoryBasedPollForCompletion()) {
        return stream.gttMemoryPollWithTimeout(&ggtt, ggttContextFence, contextFenceValue, CmdServicesMemTraceMemoryPoll::ComparisonValues::GreaterEqual, timeoutMs);
    }
    return csTraits.pollForCompletionWithTimeout(stream, timeoutMs);
}

void HardwareContextImp::pollForFenceCompletion() {
    uint32_t currentValue = 0;
    size_t pageSize = csTraits.isMemorySupported(ggtt.getMemoryBank(), 65536u)
                          ? 65536u
                          : 4096u;

    uint32_t sleepMS = 1;
    uint32_t spinCount = 0;
    constexpr uint32_t maxSpinCount = 16;
    constexpr uint32_t maxSleepMS = 4;

    do {
        if (spinCount >= maxSpinCount) {
            std::this_thread::sleep_for(std::chrono::milliseconds(sleepMS));
            // Exponential sleep time, capped by maxSleepMS.
            sleepMS = std::min(maxSleepMS, sleepMS << 1);
        } else {
            ++spinCount;
        }
        std::atomic_thread_fence(std::memory_order_acquire);
        stream.readMemory(&ggtt, ggttContextFence, &currentValue, sizeof(currentValue), ggtt.getMemoryBank(), pageSize);
    } while (currentValue != contextFenceValue);
}

void HardwareContextImp::writeAndSubmitBatchBuffer(uint64_t gfxAddress, const void *batchBuffer, size_t size, uint32_t memoryBanks, size_t pageSize) {
    pageSize = csTraits.getSupportedPageSize(memoryBanks, pageSize);

    writeMemory(
        gfxAddress,
        batchBuffer,
        size,
        memoryBanks,
        csTraits.aubHintBatchBuffer,
        pageSize);

    submitBatchBuffer(gfxAddress, false);
}

void HardwareContextImp::submitBatchBuffer(uint64_t gfxAddress, bool overrideRingHead) {
    std::vector<uint32_t> ringCommands;

    // Invalidate before the batch, as the KMD does at job start
    csTraits.addInvalidateCommands(ringCommands);
    csTraits.addBatchBufferJump(ringCommands, gfxAddress);
    csTraits.addFlushCommands(ringCommands);
    csTraits.storeFenceValue(ringCommands, ggttContextFence, contextFenceValue + 1);

    if (ringCommands.size() % 2) {
        ringCommands.push_back(0);
    }

    size_t pageSize = csTraits.isMemorySupported(ggtt.getMemoryBank(), 65536u)
                          ? 65536u
                          : 4096u;

    const uint32_t sizeCommandsInBytes = static_cast<uint32_t>(ringCommands.size() * sizeof(uint32_t));

    auto ggttLock = ggtt.obtainUniqueLock();
    if ((ringTail + sizeCommandsInBytes) >= ringSize) {
        size_t sizeToNoop = ringSize - ringTail;
        std::vector<uint32_t> noops;
        noops.insert(noops.begin(), sizeToNoop, 0);

        stream.writeMemory(
            &ggtt,
            ggttRing + ringTail,
            noops.data(),
            sizeToNoop,
            ggtt.getMemoryBank(),
            csTraits.aubHintCommandBuffer,
            pageSize);

        ringTail = 0;
        ggttLock.unlock();
        pollForCompletion();
        ggttLock.lock();
    }

    contextFenceValue++;

    stream.writeMemory(
        &ggtt,
        ggttRing + ringTail,
        ringCommands.data(),
        sizeCommandsInBytes,
        ggtt.getMemoryBank(),
        csTraits.aubHintCommandBuffer,
        pageSize);

    auto ringHead = ringTail;
    ringTail += sizeCommandsInBytes;

    if (globalSettings->LogLevel.get() & LogLevels::verbose) {
        PRINT_LOG_VERBOSE(" contextId = %d \n", this->contextId);
        PRINT_LOG_VERBOSE(" ringHead = %d \n", ringHead);
        PRINT_LOG_VERBOSE(" ringTail = %d \n", ringTail);
    }

    auto ringOffset = csTraits.offsetContext + csTraits.offsetRingRegisters;
    auto ringDataOffset = csTraits.getRingDataOffset();
    auto size = 0u;
    if (overrideRingHead) {
        // Update the LRCA with the ring buffer head and tail
        csTraits.setRingHead(pLRCA, ringHead);
        csTraits.setRingTail(pLRCA, ringTail);
        ringOffset += csTraits.offsetRingHead;

        csTraits.setRingDataHead(pRingData, ringHead);
        csTraits.setRingDataTail(pRingData, ringTail);
        ringDataOffset += csTraits.offsetRingHead;

        size = 4 * sizeof(uint32_t);
    } else {
        // Update the LRCA with the ring buffer tail
        csTraits.setRingTail(pLRCA, ringTail);
        ringOffset += csTraits.offsetRingTail;

        csTraits.setRingDataTail(pRingData, ringTail);
        ringDataOffset += csTraits.offsetRingTail;

        size = 2 * sizeof(uint32_t);
    }

    stream.writeMemory(
        &ggtt,
        ggttLRCA + ringOffset,
        pLRCA + ringOffset,
        size,
        ggtt.getMemoryBank(),
        DataTypeHintValues::TraceNotype,
        pageSize);

    if (csTraits.isRingDataEnabled()) {
        stream.writeMemory(
            &ggtt,
            ringData + ringDataOffset,
            pRingData + ringDataOffset,
            size,
            ggtt.getMemoryBank(),
            DataTypeHintValues::TraceNotype,
            pageSize);
    }

    auto lock = csTraits.obtainUniqueLock();

    if (globalSettings->EnablePreSubmitTlbInv.get()) {
        csTraits.gpu->invalidateTLB(stream, contextId, false);
    }

    submitContextsAndMarkSubmitted();
}

void HardwareContextImp::submitContextsAndMarkSubmitted() {
    if (this->contextGroupId != std::numeric_limits<uint32_t>::max()) {
        for (auto groupContext : contextGroup->contexts) {
            if (groupContext) {
                groupContext->submitted = true;
            }
        }
        csTraits.submit(stream, contextGroup->contexts, ppgtt.getNumAddressBits() != 32);
        csTraits.setLastSubmittedContextGroup(contextGroup);
    } else {
        submitted = true;
        csTraits.submit(stream, ggttLRCA, ppgtt.getNumAddressBits() != 32, contextId, priority);
        csTraits.setLastSubmittedContextGroup(nullptr);
    }
}

void HardwareContextImp::writeMemory2(AllocationParams allocationParams) {
    auto lock = stream.obtainPpgttLock();
    csTraits.gpu->invalidateRequestedTlbs(stream);

    allocationParams.pageSize = csTraits.getSupportedPageSize(allocationParams.memoryBanks, allocationParams.pageSize);
    stream.writeMemory(&ppgtt, allocationParams);
}

void HardwareContextImp::writeMemory(uint64_t gfxAddress, const void *memory, size_t size, uint32_t memoryBanks, int hint, size_t pageSize) {
    writeMemory2({gfxAddress, memory, size, memoryBanks, hint, pageSize}); // fallback to new interface
}

void HardwareContextImp::freeMemory(uint64_t gfxAddress, size_t size) {
    auto lock = stream.obtainPpgttLock();

    stream.freeMemory(&ppgtt,
                      gfxAddress,
                      size);
}

void HardwareContextImp::expectMemory(uint64_t gfxAddress, const void *memory, size_t size, uint32_t compareOperation) {
    stream.expectMemory(
        &ppgtt,
        gfxAddress,
        memory,
        size,
        compareOperation);
}

void HardwareContextImp::readMemory(uint64_t gfxAddress, void *memory, size_t size, uint32_t memoryBanks, size_t pageSize) {
    pageSize = csTraits.getSupportedPageSize(memoryBanks, pageSize);

    stream.readMemory(
        &ppgtt,
        gfxAddress,
        memory,
        size,
        memoryBanks,
        pageSize);

    if (globalSettings->LogLevel.get() & LogLevels::verbose) {
        PRINT_LOG_VERBOSE(" contextId = %d \n", this->contextId);
        uint32_t value = stream.readMMIO(csTraits.mmioEngine + 0x2234);
        PRINT_LOG_VERBOSE(" EXECLIST_STATUS = %d \n", value);

        value = stream.readMMIO(csTraits.mmioEngine + 0x2240);
        PRINT_LOG_VERBOSE(" CURRENT_LRCA = %d \n", (int)value);

        value = stream.readMMIO(csTraits.mmioEngine + 0x2034);
        PRINT_LOG_VERBOSE(" RING_HEAD = %d \n", (int)value);
        value = stream.readMMIO(csTraits.mmioEngine + 0x2030);
        PRINT_LOG_VERBOSE(" RING_TAIL = %d \n", (int)value);
    }
}

void HardwareContextImp::writeMMIO(uint32_t offset, uint32_t value) {
    stream.writeMMIO(
        offset,
        value);
}

void HardwareContextImp::dumpBufferBIN(uint64_t gfxAddress, size_t size) {
    stream.dumpBufferBIN(AubStream::PAGE_TABLE_PPGTT, gfxAddress, size, static_cast<uint32_t>(reinterpret_cast<uintptr_t>(this)));
}

void HardwareContextImp::dumpSurface(const SurfaceInfo &surfaceInfo) {
    stream.dumpSurface(AubStream::PAGE_TABLE_PPGTT, surfaceInfo, static_cast<uint32_t>(reinterpret_cast<uintptr_t>(this)));
}

uint32_t HardwareContextImp::getCurrentFence() {
    uint32_t currentValue = 0;
    size_t pageSize = csTraits.isMemorySupported(ggtt.getMemoryBank(), 65536u)
                          ? 65536u
                          : 4096u;

    std::atomic_thread_fence(std::memory_order_acquire);
    stream.readMemory(&ggtt, ggttContextFence, &currentValue, sizeof(currentValue), ggtt.getMemoryBank(), pageSize);
    return currentValue;
}

uint32_t HardwareContextImp::getExpectedFence() {
    return contextFenceValue;
}

void HardwareContextImp::resubmit() {
    auto lock = csTraits.obtainUniqueLock();

    submitContextsAndMarkSubmitted();
}

bool HardwareContextImp::isActive() {
    if (this->contextGroupId != std::numeric_limits<uint32_t>::max()) {
        auto lock = csTraits.obtainUniqueLock();
        return submitted && csTraits.isLastSubmittedContextGroup(contextGroup);
    }
    // Since this is not atimic 64b read, order of low and high part read is important.
    // Even if EXECLIST_STATUS will be modified between these reads isActive() still
    // return correct result.
    uint32_t execListStatusLo = stream.readMMIO(csTraits.mmioEngine + 0x2234);
    bool activeBit = (execListStatusLo & 0x80) != 0;
    if (!activeBit) {
        return false;
    }
    uint32_t execListStatusHi = stream.readMMIO(csTraits.mmioEngine + 0x2234 + 4);
    bool contextIdMatch = (execListStatusHi >> 7) == contextId;
    return contextIdMatch;
}

} // namespace aub_stream
