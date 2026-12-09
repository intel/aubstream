/*
 * Copyright (C) 2022-2026 Intel Corporation
 *
 * SPDX-License-Identifier: MIT
 *
 */

#include "aub_mem_dump/aub_tbx_stream.h"
#include "aub_mem_dump/aub_shm_stream.h"
#include "aub_mem_dump/page_table.h"
#include "aub_mem_dump/physical_address_allocator.h"
#include "aub_services.h"
#include "aubstream/aubstream.h"
#include "aubstream/allocation_params.h"
#include "aubstream/hint_values.h"
#include "mock_aub_stream.h"
#include "test_defaults.h"
#include "mock_tbx_socket.h"
#include "mock_aub_manager.h"

#include "gtest/gtest.h"
#include <memory>
#include "aubstream/hardware_context.h"

using namespace aub_stream;
using ::testing::_;

struct MockAubTbxStream : public AubTbxStream {
    using AubTbxStream::AubTbxStream;

    using AubTbxStream::expectMemoryTable;
    using AubTbxStream::memoryPollWithTimeout;
    using AubTbxStream::readDiscontiguousPages;
    using AubTbxStream::reserveContiguousPages;
    using AubTbxStream::writeContiguousPages;
    using AubTbxStream::writeDiscontiguousPages;
};

struct MockAubShmStream : public AubShmStream {
    using AubShmStream::AubShmStream;

    using AubShmStream::expectMemoryTable;
    using AubShmStream::memoryPollWithTimeout;
    using AubShmStream::readDiscontiguousPages;
    using AubShmStream::reserveContiguousPages;
    using AubShmStream::writeContiguousPages;
    using AubShmStream::writeDiscontiguousPages;
};

TEST(AubTbxStream, RedirectMethodsToAubFileAndTbxStreams) {
    auto fileStream = std::make_unique<MockAubFileStream>();
    auto tbxStream = std::make_unique<MockTbxStream>();

    auto aubTbxStream = std::make_unique<MockAubTbxStream>(*fileStream.get(), *tbxStream.get());

    EXPECT_CALL(*fileStream, init(_, _)).Times(1);
    EXPECT_CALL(*tbxStream, init(_, _)).Times(1);

    EXPECT_CALL(*fileStream, addComment(_)).Times(1);
    EXPECT_CALL(*tbxStream, addComment(_)).Times(1);

    EXPECT_CALL(*fileStream, declareContextForDumping(_, _)).Times(1);
    EXPECT_CALL(*tbxStream, declareContextForDumping(_, _)).Times(1);

    EXPECT_CALL(*fileStream, dumpBufferBIN(_, _, _, _)).Times(1);
    EXPECT_CALL(*tbxStream, dumpBufferBIN(_, _, _, _)).Times(1);

    EXPECT_CALL(*fileStream, dumpSurface(_, _, _)).Times(1);
    EXPECT_CALL(*tbxStream, dumpSurface(_, _, _)).Times(1);

    EXPECT_CALL(*fileStream, registerPoll(_, _, _, _, _)).Times(1);
    EXPECT_CALL(*tbxStream, registerPoll(_, _, _, _, _)).Times(1);

    EXPECT_CALL(*fileStream, writeMMIO(_, _, 0xffffffff)).Times(1);
    EXPECT_CALL(*tbxStream, writeMMIO(_, _, 0xffffffff)).Times(1);

    EXPECT_CALL(*tbxStream, readMMIO(_)).Times(1);

    EXPECT_CALL(*fileStream, expectMemoryTable(_, _, _, _)).Times(1);
    EXPECT_CALL(*tbxStream, expectMemoryTable(_, _, _, _)).Times(1);

    EXPECT_CALL(*fileStream, reserveContiguousPages(_)).Times(1);
    EXPECT_CALL(*tbxStream, reserveContiguousPages(_)).Times(1);

    EXPECT_CALL(*fileStream, readDiscontiguousPages(_, _, _)).Times(0);
    EXPECT_CALL(*tbxStream, readDiscontiguousPages(_, _, _)).Times(1);

    EXPECT_CALL(*fileStream, writeContiguousPages(_, _, _, _, _)).Times(1);
    EXPECT_CALL(*tbxStream, writeContiguousPages(_, _, _, _, _)).Times(1);

    EXPECT_CALL(*fileStream, writeDiscontiguousPages(_, _, _, _)).Times(1);
    EXPECT_CALL(*tbxStream, writeDiscontiguousPages(_, _, _, _)).Times(1);

    EXPECT_CALL(*fileStream, writeDiscontiguousPages(_, _, _)).Times(1);
    EXPECT_CALL(*tbxStream, writeDiscontiguousPages(_, _, _)).Times(1);

    aubTbxStream->init(1, *gpu);
    aubTbxStream->addComment("test");
    aubTbxStream->declareContextForDumping(0, nullptr);

    aubTbxStream->dumpBufferBIN(AubStream::PageTableType::PAGE_TABLE_PPGTT, 0x100000, 0x1000, 0);
    aubTbxStream->dumpSurface(AubStream::PageTableType::PAGE_TABLE_PPGTT, {0x100000, 0x1000, 1, 0x1000, 0x1ff, 4, 0, false, 1}, 0);

    aubTbxStream->registerPoll(10, 10, 10, false, 10);
    aubTbxStream->writeMMIO(20, 20);
    aubTbxStream->readMMIO(24);

    std::vector<PageInfo> writeInfoTable;
    aubTbxStream->expectMemoryTable(nullptr, 0, writeInfoTable, CompareOperationValues::CompareEqual);

    std::vector<uint64_t> entries;
    aubTbxStream->reserveContiguousPages(entries);

    aubTbxStream->readDiscontiguousPages(nullptr, 0, writeInfoTable);

    aubTbxStream->writeContiguousPages(nullptr, 0, 0x10000, 0, 0);
    aubTbxStream->writeDiscontiguousPages(nullptr, 0, writeInfoTable, 0);

    std::vector<PageEntryInfo> entryInfoTable;
    aubTbxStream->writeDiscontiguousPages(entryInfoTable, 0, 0);
}

TEST(AubTbxStream, RedirectMethodsToTbxStreamOnlyWhenAubFileStreamIsPaused) {
    auto fileStream = std::make_unique<MockAubFileStream>();
    auto tbxStream = std::make_unique<MockTbxStream>();

    auto aubTbxStream = std::make_unique<MockAubTbxStream>(*fileStream.get(), *tbxStream.get());
    aubTbxStream->pauseAubFileStream(true);

    EXPECT_CALL(*fileStream, init(_, _)).Times(1);
    EXPECT_CALL(*tbxStream, init(_, _)).Times(1);

    EXPECT_CALL(*fileStream, addComment(_)).Times(0);
    EXPECT_CALL(*tbxStream, addComment(_)).Times(1);

    EXPECT_CALL(*fileStream, declareContextForDumping(_, _)).Times(0);
    EXPECT_CALL(*tbxStream, declareContextForDumping(_, _)).Times(1);

    EXPECT_CALL(*fileStream, dumpBufferBIN(_, _, _, _)).Times(0);
    EXPECT_CALL(*tbxStream, dumpBufferBIN(_, _, _, _)).Times(1);

    EXPECT_CALL(*fileStream, dumpSurface(_, _, _)).Times(0);
    EXPECT_CALL(*tbxStream, dumpSurface(_, _, _)).Times(1);

    EXPECT_CALL(*fileStream, registerPoll(_, _, _, _, _)).Times(0);
    EXPECT_CALL(*tbxStream, registerPoll(_, _, _, _, _)).Times(1);

    EXPECT_CALL(*fileStream, writeMMIO(_, _, _)).Times(0);
    EXPECT_CALL(*tbxStream, writeMMIO(_, _, 0xffffffff)).Times(1);

    EXPECT_CALL(*tbxStream, readMMIO(_)).Times(1);

    EXPECT_CALL(*fileStream, writePCICFG(_, _)).Times(0);
    EXPECT_CALL(*tbxStream, writePCICFG(_, _)).Times(1);

    EXPECT_CALL(*tbxStream, readPCICFG(_)).Times(1);

    EXPECT_CALL(*fileStream, expectMemoryTable(_, _, _, _)).Times(0);
    EXPECT_CALL(*tbxStream, expectMemoryTable(_, _, _, _)).Times(1);

    EXPECT_CALL(*fileStream, reserveContiguousPages(_)).Times(0);
    EXPECT_CALL(*tbxStream, reserveContiguousPages(_)).Times(1);

    EXPECT_CALL(*fileStream, readDiscontiguousPages(_, _, _)).Times(0);
    EXPECT_CALL(*tbxStream, readDiscontiguousPages(_, _, _)).Times(1);

    EXPECT_CALL(*fileStream, writeContiguousPages(_, _, _, _, _)).Times(0);
    EXPECT_CALL(*tbxStream, writeContiguousPages(_, _, _, _, _)).Times(1);

    EXPECT_CALL(*fileStream, writeDiscontiguousPages(_, _, _, _)).Times(0);
    EXPECT_CALL(*tbxStream, writeDiscontiguousPages(_, _, _, _)).Times(1);

    EXPECT_CALL(*fileStream, writeDiscontiguousPages(_, _, _)).Times(0);
    EXPECT_CALL(*tbxStream, writeDiscontiguousPages(_, _, _)).Times(1);

    aubTbxStream->init(1, *gpu);
    aubTbxStream->addComment("test");
    aubTbxStream->declareContextForDumping(0, nullptr);

    aubTbxStream->dumpBufferBIN(AubStream::PageTableType::PAGE_TABLE_PPGTT, 0x100000, 0x1000, 0);
    aubTbxStream->dumpSurface(AubStream::PageTableType::PAGE_TABLE_PPGTT, {0x100000, 0x1000, 1, 0x1000, 0x1ff, 4, 0, false, 1}, 0);

    aubTbxStream->registerPoll(10, 10, 10, false, 10);
    aubTbxStream->writeMMIO(20, 20);
    aubTbxStream->readMMIO(24);

    aubTbxStream->writePCICFG(0x88, 30);
    aubTbxStream->readPCICFG(0x84);

    std::vector<PageInfo> writeInfoTable;
    aubTbxStream->expectMemoryTable(nullptr, 0, writeInfoTable, CompareOperationValues::CompareEqual);

    std::vector<uint64_t> entries;
    aubTbxStream->reserveContiguousPages(entries);

    aubTbxStream->readDiscontiguousPages(nullptr, 0, writeInfoTable);

    aubTbxStream->writeContiguousPages(nullptr, 0, 0x10000, 0, 0);
    aubTbxStream->writeDiscontiguousPages(nullptr, 0, writeInfoTable, 0);

    std::vector<PageEntryInfo> entryInfoTable;
    aubTbxStream->writeDiscontiguousPages(entryInfoTable, 0, 0);
}

TEST(AubTbxStream, RedirectMethodsToTbxStreamOnlyWhenTbxStreamIsPaused) {
    auto fileStream = std::make_unique<MockAubFileStream>();
    auto tbxShmStream = std::make_unique<MockTbxShmStream>(mode::aubFileAndShm);

    auto aubShmStream = std::make_unique<MockAubShmStream>(*fileStream.get(), *tbxShmStream.get());
    aubShmStream->blockMemWritesViaTbxStream(true);

    EXPECT_CALL(*fileStream, init(_, _)).Times(1);
    EXPECT_CALL(*tbxShmStream, init(_, _)).Times(1);

    EXPECT_CALL(*fileStream, addComment(_)).Times(1);
    EXPECT_CALL(*tbxShmStream, addComment(_)).Times(1);

    EXPECT_CALL(*fileStream, declareContextForDumping(_, _)).Times(1);
    EXPECT_CALL(*tbxShmStream, declareContextForDumping(_, _)).Times(1);

    EXPECT_CALL(*fileStream, dumpBufferBIN(_, _, _, _)).Times(1);
    EXPECT_CALL(*tbxShmStream, dumpBufferBIN(_, _, _, _)).Times(1);

    EXPECT_CALL(*fileStream, dumpSurface(_, _, _)).Times(1);
    EXPECT_CALL(*tbxShmStream, dumpSurface(_, _, _)).Times(1);

    EXPECT_CALL(*fileStream, registerPoll(_, _, _, _, _)).Times(1);
    EXPECT_CALL(*tbxShmStream, registerPoll(_, _, _, _, _)).Times(1);

    EXPECT_CALL(*fileStream, writeMMIO(_, _, 0xffffffff)).Times(1);
    EXPECT_CALL(*tbxShmStream, writeMMIO(_, _, 0xffffffff)).Times(1);

    EXPECT_CALL(*tbxShmStream, readMMIO(_)).Times(1);

    EXPECT_CALL(*tbxShmStream, readPCICFG(_)).Times(1);

    EXPECT_CALL(*fileStream, expectMemoryTable(_, _, _, _)).Times(1);
    EXPECT_CALL(*tbxShmStream, expectMemoryTable(_, _, _, _)).Times(1);

    EXPECT_CALL(*fileStream, reserveContiguousPages(_)).Times(1);
    EXPECT_CALL(*tbxShmStream, reserveContiguousPages(_)).Times(1);

    EXPECT_CALL(*fileStream, writeContiguousPages(_, _, _, _, _)).Times(1);
    EXPECT_CALL(*tbxShmStream, writeContiguousPages(_, _, _, _, _)).Times(0);

    EXPECT_CALL(*fileStream, writeDiscontiguousPages(_, _, _, _)).Times(1);
    EXPECT_CALL(*tbxShmStream, writeDiscontiguousPages(_, _, _, _)).Times(0);

    EXPECT_CALL(*fileStream, writeDiscontiguousPages(_, _, _)).Times(1);
    EXPECT_CALL(*tbxShmStream, writeDiscontiguousPages(_, _, _)).Times(0);

    aubShmStream->init(1, *gpu);
    aubShmStream->addComment("test");
    aubShmStream->declareContextForDumping(0, nullptr);

    aubShmStream->dumpBufferBIN(AubStream::PageTableType::PAGE_TABLE_PPGTT, 0x100000, 0x1000, 0);
    aubShmStream->dumpSurface(AubStream::PageTableType::PAGE_TABLE_PPGTT, {0x100000, 0x1000, 1, 0x1000, 0x1ff, 4, 0, false, 1}, 0);

    aubShmStream->registerPoll(10, 10, 10, false, 10);
    aubShmStream->writeMMIO(20, 20);
    aubShmStream->readMMIO(24);

    aubShmStream->readPCICFG(0x84);

    std::vector<PageInfo> writeInfoTable;
    aubShmStream->expectMemoryTable(nullptr, 0, writeInfoTable, CompareOperationValues::CompareEqual);

    std::vector<uint64_t> entries;
    aubShmStream->reserveContiguousPages(entries);

    aubShmStream->writeContiguousPages(nullptr, 0, 0x10000, 0, 0);
    aubShmStream->writeDiscontiguousPages(nullptr, 0, writeInfoTable, 0);

    std::vector<PageEntryInfo> entryInfoTable;
    aubShmStream->writeDiscontiguousPages(entryInfoTable, 0, 0);
}

TEST(AubTbxStream, givenBlockedTbxStreamWhenWriteMemoryThenPendingWriteRetainedUntilUnblock) {
    auto fileStream = std::make_unique<MockAubFileStream>();
    auto tbxShmStream = std::make_unique<MockTbxShmStream>(mode::aubFileAndShm);
    auto aubShmStream = std::make_unique<MockAubShmStream>(*fileStream.get(), *tbxShmStream.get());

    PhysicalAddressAllocatorSimple allocator;
    PML4 ppgtt(*gpu, &allocator, MEMORY_BANK_SYSTEM);
    const uint64_t gfxAddress = 0x1000;

    // While TBX is blocked: AUB gets PT writes, TBX does not; pendingWrite must stay true
    aubShmStream->blockMemWritesViaTbxStream(true);
    EXPECT_CALL(*tbxShmStream, writeDiscontiguousPages(::testing::An<const std::vector<PageEntryInfo> &>(), ::testing::_, ::testing::_)).Times(0);
    aubShmStream->AubStream::writeMemory(&ppgtt, {gfxAddress, nullptr, 4096, MEMORY_BANK_SYSTEM, DataTypeHintValues::TraceNotype, 4096});

    auto *pdp = ppgtt.getChild(ppgtt.getIndex(gfxAddress));
    ASSERT_NE(nullptr, pdp);
    auto *pde = pdp->getChild(pdp->getIndex(gfxAddress));
    ASSERT_NE(nullptr, pde);
    auto *pte = pde->getChild(pde->getIndex(gfxAddress));
    ASSERT_NE(nullptr, pte);
    EXPECT_TRUE(pdp->isPendingWrite());
    EXPECT_TRUE(pde->isPendingWrite());
    EXPECT_TRUE(pte->isPendingWrite());

    // On unblock: TBX must receive the pending PT entries and pendingWrite must be cleared
    aubShmStream->blockMemWritesViaTbxStream(false);
    EXPECT_CALL(*tbxShmStream, writeDiscontiguousPages(::testing::An<const std::vector<PageEntryInfo> &>(), ::testing::_, ::testing::_)).Times(::testing::AtLeast(1));
    aubShmStream->AubStream::writeMemory(&ppgtt, {gfxAddress, nullptr, 4096, MEMORY_BANK_SYSTEM, DataTypeHintValues::TraceNotype, 4096});

    EXPECT_FALSE(pdp->isPendingWrite());
    EXPECT_FALSE(pde->isPendingWrite());
    EXPECT_FALSE(pte->isPendingWrite());
}

TEST(TbxStream, GivenMmioReadFailWhenPollingForCompletionThenFunctionReturnsEarly) {
    auto tbxStream = std::make_unique<MockTbxStream>();
    auto socket = new MockTbxSocketsImp();

    tbxStream->socket = socket;

    EXPECT_CALL(*socket, readMMIO(_, _)).Times(1).WillOnce(::testing::Return(false));

    EXPECT_CALL(*tbxStream, registerPoll(0x2234, 1, 1, false, _)).Times(1).WillOnce(::testing::Invoke([&](uint32_t registerOffset, uint32_t mask, uint32_t desiredValue, bool pollNotEqual, uint32_t timeoutAction) { tbxStream->TbxStream::registerPoll(registerOffset, mask, desiredValue, pollNotEqual, timeoutAction); }));

    tbxStream->registerPoll(0x2234, 1, 1, false, CmdServicesMemTraceRegisterPoll::TimeoutActionValues::Abort);
}

TEST(TbxStream, givenMmioReadFailureWithoutOutputWhenReadingThenReturnZero) {
    TbxStream stream;
    auto socket = new ::testing::NiceMock<MockTbxSocketsImp>();
    stream.socket = socket;

    EXPECT_CALL(*socket, readMMIO(0x1234, _)).WillOnce(::testing::DoAll(::testing::SetArgPointee<1>(0xA5A55A5Au), ::testing::Return(true)));
    EXPECT_EQ(0xA5A55A5Au, stream.readMMIO(0x1234));

    EXPECT_CALL(*socket, readMMIO(0x1234, _)).WillOnce(::testing::Return(false));
    EXPECT_EQ(0u, stream.readMMIO(0x1234));
}

TEST(TbxStream, GivenNoContextExecutedWhenPollingForCompletionThenFunctionReturnsEarly) {
    auto tbxStream = std::make_unique<MockTbxStream>();
    auto socket = new MockTbxSocketsImp();

    tbxStream->socket = socket;

    EXPECT_CALL(*socket, readMMIO(_, _)).Times(1).WillOnce(::testing::Invoke([&](uint32_t offset, uint32_t *data) { *data = 1<<12 | 1; return true; }));

    EXPECT_CALL(*tbxStream, registerPoll(0x2234, 1, 1, false, _)).Times(1).WillOnce(::testing::Invoke([&](uint32_t registerOffset, uint32_t mask, uint32_t desiredValue, bool pollNotEqual, uint32_t timeoutAction) { tbxStream->TbxStream::registerPoll(registerOffset, mask, desiredValue, pollNotEqual, timeoutAction); }));

    tbxStream->registerPoll(0x2234, 1, 1, false, CmdServicesMemTraceRegisterPoll::TimeoutActionValues::Abort);
}

TEST(TbxStream, SocketProperClosingAtModeTbxWhenCloseSocketFunctionIsCall) {

    auto tbxStream = std::make_unique<MockTbxStream>();
    auto socket = new MockTbxSocketsImp();

    MockAubManager aubManager(createGpuFunc(), 1, defaultHBMSizePerDevice, 0u, true, mode::tbx);
    aubManager.initialize();

    tbxStream->socket = socket;

    EXPECT_CALL(*socket, close()).Times(1);

    aubManager.closeSocket();
}

TEST(TbxStream, SocketProperClosingAtModeAubTbxWhenCloseSocketFunctionIsCall) {

    auto tbxStream = std::make_unique<MockTbxStream>();
    auto socket = new MockTbxSocketsImp();

    MockAubManager aubManager(createGpuFunc(), 1, defaultHBMSizePerDevice, 0u, true, mode::aubFileAndTbx);
    aubManager.initialize();

    tbxStream->socket = socket;

    EXPECT_CALL(*socket, close()).Times(1);

    aubManager.closeSocket();
}

using AubShmStreamTest = ::testing::Test;

TEST(AubShmStreamTest, givenMmioReadFailureWithoutOutputWhenReadingThenReturnZero) {
    for (auto streamMode : {mode::tbxShm, mode::tbxShm3, mode::tbxShm4}) {
        SCOPED_TRACE(streamMode);
        TbxShmStream stream(streamMode);
        auto socket = new ::testing::NiceMock<MockTbxSocketsImp>();
        stream.socket = socket;

        EXPECT_CALL(*socket, readMMIO(0x1234, _)).WillOnce(::testing::DoAll(::testing::SetArgPointee<1>(0xA5A55A5Au), ::testing::Return(true)));
        EXPECT_EQ(0xA5A55A5Au, stream.readMMIO(0x1234));

        EXPECT_CALL(*socket, readMMIO(0x1234, _)).WillOnce(::testing::Return(false));
        EXPECT_EQ(0u, stream.readMMIO(0x1234));
    }
}

TEST(AubShmStreamTest, givenMaskedMmioWriteWhenReadingThroughStreamThenPreserveUnmaskedBits) {
    struct MockWriteMmioSocket : public MockTbxSocketsImp {
        MOCK_METHOD2(writeMMIO, bool(uint32_t offset, uint32_t value));
    };

    for (auto streamMode : {mode::tbxShm, mode::tbxShm3, mode::tbxShm4}) {
        MockReadMMIOTbxShmStream stream(streamMode);
        auto socket = new ::testing::NiceMock<MockWriteMmioSocket>();
        stream.socket = socket;

        EXPECT_CALL(stream, readMMIO(0x1234)).WillOnce(::testing::Return(0xA5A55A5A));
        EXPECT_CALL(*socket, readMMIO(_, _)).Times(0);
        EXPECT_CALL(*socket, writeMMIO(0x1234, 0xA5A55ADA)).WillOnce(::testing::Return(true));
        stream.writeMMIO(0x1234, 0x80, 0x80);

        EXPECT_CALL(*socket, writeMMIO(0x1234, 0x12345678)).WillOnce(::testing::Return(true));
        stream.writeMMIO(0x1234, 0x12345678);
    }
}

TEST(AubShmStreamTest, writeContiguousPagesInSHMModeWithCorrectValuesThenTranslateCallIsExpected) {
    MockTbxShmStream stream(mode::tbxShm);
    uint64_t inVal = 1977;
    uint64_t outVal = 0;
    stream.baseInit([&outVal](uint64_t physAddress, size_t size, bool isLocalMemory, void *&p, size_t &availableSize) {
        EXPECT_EQ(physAddress, 0x1AC000);
        EXPECT_EQ(size, sizeof(inVal));
        p = &outVal;
        availableSize = size;
    });
    EXPECT_CALL(stream, checkSocketAlive()).Times(1);
    stream.baseWriteContiguousPages(&inVal, sizeof(inVal), 0x1AC000, aub_stream::AddressSpaceValues::TraceNonlocal, 0);
    EXPECT_EQ(inVal, outVal);
}

TEST(AubShmStreamTest, writeContiguousPagesInSHM3ModeWithCorrectValuesThenTranslateCallIsExpected) {
    MockTbxShmStream stream(mode::tbxShm3);
    uint64_t inVal = 1977;
    uint64_t outVal = 0;
    stream.baseInit([&outVal](uint64_t physAddress, size_t size, bool isLocalMemory, void *&p, size_t &availableSize) {
        EXPECT_EQ(physAddress, 0x1AC000);
        EXPECT_EQ(size, sizeof(inVal));
        p = &outVal;
        availableSize = size;
    });
    EXPECT_CALL(stream, checkSocketAlive()).Times(1);
    stream.baseWriteContiguousPages(&inVal, sizeof(inVal), 0x1AC000, aub_stream::AddressSpaceValues::TraceNonlocal, 0);
    EXPECT_EQ(inVal, outVal);
}

TEST(AubShmStreamTest, writeContiguousPagesInSHM4ModeWithCorrectValuesThenTranslateCallIsExpected) {
    MockTbxShmStream stream(mode::tbxShm4);
    uint64_t inVal = 1977;
    uint64_t outVal = 0;
    stream.baseInit([&outVal](uint64_t physAddress, size_t size, bool isLocalMemory, void *&p, size_t &availableSize) {
        EXPECT_EQ(physAddress, 0x1AB000);
        EXPECT_EQ(size, sizeof(inVal));
        p = &outVal;
        availableSize = size;
    });
    EXPECT_CALL(stream, checkSocketAlive()).Times(1);
    stream.baseWriteContiguousPages(&inVal, sizeof(inVal), 0x1AB000, aub_stream::AddressSpaceValues::TraceNonlocal, 0);
    EXPECT_EQ(inVal, outVal);
}

TEST(AubShmStreamTest, SocketProperClosingAtModeTbxShmWhenCloseSocketFunctionIsCall) {
    MockTbxShmStream stream(mode::tbxShm);
    uint64_t inVal = 1977;
    uint64_t outVal = 0;
    stream.baseInit([&outVal](uint64_t physAddress, size_t size, bool isLocalMemory, void *&p, size_t &availableSize) {
        EXPECT_EQ(physAddress, 0x1AB000);
        EXPECT_EQ(size, sizeof(inVal));
        p = &outVal;
        availableSize = size;
    });

    auto socket = new MockTbxSocketsImp();

    uint8_t sysMem[0x1000];
    uint8_t lMem[0x1000];
    SharedMemoryInfo sharedMemoryInfo = {sysMem, 0x1000, lMem, 0x1000};
    MockAubManager aubManager(createGpuFunc(), 1, defaultHBMSizePerDevice, 0u, true, mode::tbxShm, sharedMemoryInfo);
    aubManager.initialize();

    stream.socket = socket;

    EXPECT_CALL(*socket, close()).Times(1);

    aubManager.closeSocket();
}

struct PollTimeoutTbxStream : public TbxStream {
    using TbxStream::memoryPollWithTimeout;
};

struct PollTimeoutTbxShmStream : public TbxShmStream {
    PollTimeoutTbxShmStream() : TbxShmStream(mode::tbxShm) {}
    using TbxShmStream::memoryPollWithTimeout;
    using TbxShmStream::translatePhysicalAddressToSystemMemory;
};

constexpr uint32_t pollRegisterOffset = 0x2234;
constexpr uint32_t pollRegisterMask = 0x100;
constexpr uint32_t pollMemoryValue = 1u;
constexpr uint32_t pollTimeoutMs = 5u;

TEST(TbxStream, givenRegisterValueNotReachedWhenPollingRegisterWithTimeoutThenFalseIsReturned) {
    PollTimeoutTbxStream stream;
    auto socket = new ::testing::NiceMock<MockTbxSocketsImp>();
    stream.socket = socket;

    EXPECT_CALL(*socket, readMMIO(pollRegisterOffset, _)).WillRepeatedly(::testing::DoAll(::testing::SetArgPointee<1>(0u), ::testing::Return(true)));

    EXPECT_FALSE(stream.registerPollWithTimeout(pollRegisterOffset, pollRegisterMask, pollRegisterMask, false, CmdServicesMemTraceRegisterPoll::TimeoutActionValues::Abort, 0u));
}

TEST(TbxStream, givenRegisterValueReachedWhenPollingRegisterWithTimeoutThenTrueIsReturned) {
    PollTimeoutTbxStream stream;
    auto socket = new ::testing::NiceMock<MockTbxSocketsImp>();
    stream.socket = socket;

    EXPECT_CALL(*socket, readMMIO(pollRegisterOffset, _)).WillOnce(::testing::DoAll(::testing::SetArgPointee<1>(pollRegisterMask), ::testing::Return(true)));

    EXPECT_TRUE(stream.registerPollWithTimeout(pollRegisterOffset, pollRegisterMask, pollRegisterMask, false, CmdServicesMemTraceRegisterPoll::TimeoutActionValues::Abort, 0u));
}

TEST(TbxStream, givenMemoryValueNotReachedWhenPollingMemoryWithTimeoutThenFalseIsReturnedAndReachedValueReturnsTrue) {
    PollTimeoutTbxStream stream;
    auto socket = new ::testing::NiceMock<MockTbxSocketsImp>();
    socket->frontdoorMode = true;
    stream.socket = socket;
    uint32_t memoryValue = 0u;
    const std::vector<PageInfo> entries = {{0x1000, sizeof(uint32_t), false, 0}};

    EXPECT_CALL(*socket, readMemoryExt(_, _, sizeof(uint32_t), _)).WillRepeatedly(::testing::Invoke([&memoryValue](uint64_t offset, void *data, size_t size, bool isLocalMem) {
        *static_cast<uint32_t *>(data) = memoryValue;
        return true;
    }));

    EXPECT_FALSE(stream.memoryPollWithTimeout(entries, pollMemoryValue, CmdServicesMemTraceMemoryPoll::ComparisonValues::Equal, 0u));

    memoryValue = pollMemoryValue;
    EXPECT_TRUE(stream.memoryPollWithTimeout(entries, pollMemoryValue, CmdServicesMemTraceMemoryPoll::ComparisonValues::Equal, 0u));
}

TEST(TbxStream, givenRegisterReadFailureWhenPollingRegisterWithTimeoutThenFalseIsReturned) {
    PollTimeoutTbxStream stream;
    auto socket = new ::testing::NiceMock<MockTbxSocketsImp>();
    stream.socket = socket;

    EXPECT_CALL(*socket, readMMIO(pollRegisterOffset, _)).WillOnce(::testing::Return(false));

    EXPECT_FALSE(stream.registerPollWithTimeout(pollRegisterOffset, pollRegisterMask, pollRegisterMask, false, CmdServicesMemTraceRegisterPoll::TimeoutActionValues::Abort, pollTimeoutMs));
}

TEST(TbxStream, givenMemoryReadFailureWhenPollingMemoryWithTimeoutThenFalseIsReturned) {
    PollTimeoutTbxStream stream;
    auto socket = new ::testing::NiceMock<MockTbxSocketsImp>();
    socket->frontdoorMode = true;
    stream.socket = socket;
    const std::vector<PageInfo> entries = {{0x1000, sizeof(uint32_t), false, 0}};

    EXPECT_CALL(*socket, readMemoryExt(_, _, sizeof(uint32_t), _)).WillOnce(::testing::Return(false));

    EXPECT_FALSE(stream.memoryPollWithTimeout(entries, pollMemoryValue, CmdServicesMemTraceMemoryPoll::ComparisonValues::Equal, pollTimeoutMs));
}

TEST(TbxShmStream, givenRegisterReadFailureWhenPollingRegisterWithTimeoutThenFalseIsReturned) {
    PollTimeoutTbxShmStream stream;
    auto socket = new ::testing::NiceMock<MockTbxSocketsImp>();
    stream.socket = socket;

    EXPECT_CALL(*socket, readMMIO(pollRegisterOffset, _)).WillOnce(::testing::Return(false));

    EXPECT_FALSE(stream.registerPollWithTimeout(pollRegisterOffset, pollRegisterMask, 0u, false, CmdServicesMemTraceRegisterPoll::TimeoutActionValues::Abort, pollTimeoutMs));
}

TEST(TbxShmStream, givenRegisterValueNotReachedWhenPollingRegisterWithTimeoutThenFalseIsReturnedAndReachedValueReturnsTrue) {
    PollTimeoutTbxShmStream stream;
    auto socket = new ::testing::NiceMock<MockTbxSocketsImp>();
    stream.socket = socket;
    uint32_t registerValue = 0u;

    EXPECT_CALL(*socket, readMMIO(pollRegisterOffset, _)).WillRepeatedly(::testing::Invoke([&registerValue](uint32_t offset, uint32_t *data) {
        *data = registerValue;
        return true;
    }));

    EXPECT_FALSE(stream.registerPollWithTimeout(pollRegisterOffset, pollRegisterMask, pollRegisterMask, false, CmdServicesMemTraceRegisterPoll::TimeoutActionValues::Abort, 0u));

    registerValue = pollRegisterMask;
    EXPECT_TRUE(stream.registerPollWithTimeout(pollRegisterOffset, pollRegisterMask, pollRegisterMask, false, CmdServicesMemTraceRegisterPoll::TimeoutActionValues::Abort, 0u));
}

TEST(TbxShmStream, givenMemoryValueNotReachedWhenPollingMemoryWithTimeoutThenFalseIsReturnedAndReachedValueReturnsTrue) {
    PollTimeoutTbxShmStream stream;
    uint32_t memoryValue = 0u;
    stream.translatePhysicalAddressToSystemMemory = [&memoryValue](uint64_t physAddress, size_t size, bool isLocalMemory, void *&p, size_t &availableSize) {
        p = &memoryValue;
        availableSize = sizeof(memoryValue);
    };
    const std::vector<PageInfo> entries = {{0x1000, sizeof(uint32_t), false, 0}};

    EXPECT_FALSE(stream.memoryPollWithTimeout(entries, pollMemoryValue, CmdServicesMemTraceMemoryPoll::ComparisonValues::Equal, 0u));

    memoryValue = pollMemoryValue;
    EXPECT_TRUE(stream.memoryPollWithTimeout(entries, pollMemoryValue, CmdServicesMemTraceMemoryPoll::ComparisonValues::Equal, 0u));
}

TEST(AubTbxStream, givenAubFileStreamNotPausedWhenPollingWithTimeoutThenAubFileIsPolledAndTbxResultIsReturned) {
    auto fileStream = std::make_unique<MockAubFileStream>();
    auto tbxStream = std::make_unique<MockTbxStream>();
    auto aubTbxStream = std::make_unique<MockAubTbxStream>(*fileStream.get(), *tbxStream.get());

    EXPECT_CALL(*fileStream, registerPoll(_, _, _, _, _)).Times(1);
    EXPECT_CALL(*tbxStream, registerPollWithTimeout(_, _, _, _, _, pollTimeoutMs)).WillOnce(::testing::Return(false));
    EXPECT_CALL(*fileStream, memoryPoll(_, _, _)).Times(1);
    EXPECT_CALL(*tbxStream, memoryPollWithTimeout(_, _, _, pollTimeoutMs)).WillOnce(::testing::Return(true));

    EXPECT_FALSE(aubTbxStream->registerPollWithTimeout(10, 10, 10, false, 10, pollTimeoutMs));
    EXPECT_TRUE(aubTbxStream->memoryPollWithTimeout({}, 10, 10, pollTimeoutMs));
}

TEST(AubTbxStream, givenAubFileStreamPausedWhenPollingWithTimeoutThenOnlyTbxStreamIsPolled) {
    auto fileStream = std::make_unique<MockAubFileStream>();
    auto tbxStream = std::make_unique<MockTbxStream>();
    auto aubTbxStream = std::make_unique<MockAubTbxStream>(*fileStream.get(), *tbxStream.get());
    aubTbxStream->pauseAubFileStream(true);

    EXPECT_CALL(*fileStream, registerPoll(_, _, _, _, _)).Times(0);
    EXPECT_CALL(*tbxStream, registerPollWithTimeout(_, _, _, _, _, pollTimeoutMs)).WillOnce(::testing::Return(true));
    EXPECT_CALL(*fileStream, memoryPoll(_, _, _)).Times(0);
    EXPECT_CALL(*tbxStream, memoryPollWithTimeout(_, _, _, pollTimeoutMs)).WillOnce(::testing::Return(false));

    EXPECT_TRUE(aubTbxStream->registerPollWithTimeout(10, 10, 10, false, 10, pollTimeoutMs));
    EXPECT_FALSE(aubTbxStream->memoryPollWithTimeout({}, 10, 10, pollTimeoutMs));
}

TEST(AubShmStream, givenAubFileStreamNotPausedWhenPollingWithTimeoutThenAubFileIsPolledAndShmResultIsReturned) {
    auto fileStream = std::make_unique<MockAubFileStream>();
    auto tbxShmStream = std::make_unique<MockTbxShmStream>(mode::aubFileAndShm);
    auto aubShmStream = std::make_unique<MockAubShmStream>(*fileStream.get(), *tbxShmStream.get());

    EXPECT_CALL(*fileStream, registerPoll(_, _, _, _, _)).Times(1);
    EXPECT_CALL(*tbxShmStream, registerPollWithTimeout(_, _, _, _, _, pollTimeoutMs)).WillOnce(::testing::Return(false));
    EXPECT_CALL(*fileStream, memoryPoll(_, _, _)).Times(1);
    EXPECT_CALL(*tbxShmStream, memoryPollWithTimeout(_, _, _, pollTimeoutMs)).WillOnce(::testing::Return(true));

    EXPECT_FALSE(aubShmStream->registerPollWithTimeout(10, 10, 10, false, 10, pollTimeoutMs));
    EXPECT_TRUE(aubShmStream->memoryPollWithTimeout({}, 10, 10, pollTimeoutMs));
}

TEST(AubShmStream, givenAubFileStreamPausedWhenPollingWithTimeoutThenOnlyShmStreamIsPolled) {
    auto fileStream = std::make_unique<MockAubFileStream>();
    auto tbxShmStream = std::make_unique<MockTbxShmStream>(mode::aubFileAndShm);
    auto aubShmStream = std::make_unique<MockAubShmStream>(*fileStream.get(), *tbxShmStream.get());
    aubShmStream->pauseAubFileStream(true);

    EXPECT_CALL(*fileStream, registerPoll(_, _, _, _, _)).Times(0);
    EXPECT_CALL(*tbxShmStream, registerPollWithTimeout(_, _, _, _, _, pollTimeoutMs)).WillOnce(::testing::Return(true));
    EXPECT_CALL(*fileStream, memoryPoll(_, _, _)).Times(0);
    EXPECT_CALL(*tbxShmStream, memoryPollWithTimeout(_, _, _, pollTimeoutMs)).WillOnce(::testing::Return(false));

    EXPECT_TRUE(aubShmStream->registerPollWithTimeout(10, 10, 10, false, 10, pollTimeoutMs));
    EXPECT_FALSE(aubShmStream->memoryPollWithTimeout({}, 10, 10, pollTimeoutMs));
}
