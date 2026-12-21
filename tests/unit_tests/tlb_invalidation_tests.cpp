/*
 * Copyright (C) 2026 Intel Corporation
 *
 * SPDX-License-Identifier: MIT
 *
 */

#include "aub_mem_dump/gpu.h"

#include "aubstream/hardware_context.h"
#include "test_defaults.h"
#include "tests/unit_tests/command_stream_helper_tests.h"
#include "tests/unit_tests/mock_aub_manager.h"
#include "tests/unit_tests/mock_aub_stream.h"

#include "test.h"

#include <vector>

using namespace aub_stream;
using ::testing::_;
using ::testing::Return;

namespace {
constexpr uint32_t tlbInvalidationDescriptorDword0 = 0x0CF7C;
constexpr uint32_t tlbInvalidationDescriptorDword1 = 0x0CF80;
constexpr uint32_t invalidateAllMappingsDescriptorDword0 = 0x1;
constexpr uint32_t maxAckStatusReads = 11;
constexpr uint32_t maxSocketAckStatusReads = 129;
} // namespace

using TlbInvalidationTest = CommandStreamerHelperTest;

HWTEST_F(TlbInvalidationTest, givenTlbInvalidationDescriptorSupportedWhenInvalidatingAllTlbsThenInvalidateAllDescriptorIsWrittenOnEveryDeviceWithDword0Last, HwMatcher::coreUsesAsidTlbInvalidationDescriptor) {
    constexpr uint32_t devicesCount = 2;
    EXPECT_CALL(stream, getStreamMode()).WillRepeatedly(Return(mode::tbx));
    EXPECT_CALL(stream, registerPoll(_, _, _, _, _)).Times(0);
    ::testing::InSequence sequence;
    for (uint32_t device = 0; device < devicesCount; device++) {
        const uint32_t mmioDevice = device * mmioDeviceOffset;
        EXPECT_CALL(stream, writeMMIO(mmioDevice + tlbInvalidationDescriptorDword1, 0u, 0xffffffff)).Times(1);
        EXPECT_CALL(stream, writeMMIO(mmioDevice + tlbInvalidationDescriptorDword0, invalidateAllMappingsDescriptorDword0, 0xffffffff)).Times(1);
        EXPECT_CALL(stream, readMMIO(mmioDevice + tlbInvalidationDescriptorDword0)).WillOnce(Return(0u));
    }

    EXPECT_TRUE(gpu->invalidateAllTLBs(stream, devicesCount));
}

HWTEST_F(TlbInvalidationTest, givenTlbInvalidationDescriptorSupportedAndAubFileStreamWhenAckIsReceivedThenAckPollIsRecordedOnEveryDevice, HwMatcher::coreUsesAsidTlbInvalidationDescriptor) {
    constexpr uint32_t devicesCount = 2;
    EXPECT_CALL(stream, writeMMIO(_, _, _)).Times(::testing::AnyNumber());
    EXPECT_CALL(stream, readMMIO(_)).WillRepeatedly(Return(0u));
    EXPECT_CALL(stream, getStreamMode()).WillRepeatedly(Return(mode::aubFile));
    for (uint32_t device = 0; device < devicesCount; device++) {
        EXPECT_CALL(stream, registerPoll(device * mmioDeviceOffset + tlbInvalidationDescriptorDword0, 0b1u, 0u, false, static_cast<uint32_t>(CmdServicesMemTraceRegisterPoll::TimeoutActionValues::Abort))).Times(1);
    }

    EXPECT_TRUE(gpu->invalidateAllTLBs(stream, devicesCount));
}

HWTEST_F(TlbInvalidationTest, givenTlbInvalidationDescriptorSupportedAndAckPendingWhenInvalidatingAllTlbsThenAckIsPolledUntilValidBitIsCleared, HwMatcher::coreUsesAsidTlbInvalidationDescriptor) {
    EXPECT_CALL(stream, writeMMIO(_, _, _)).Times(::testing::AnyNumber());
    EXPECT_CALL(stream, readMMIO(tlbInvalidationDescriptorDword0)).WillOnce(Return(1u)).WillOnce(Return(1u)).WillOnce(Return(0u));

    gpu->invalidateAllTLBs(stream, 1);
}

HWTEST_F(TlbInvalidationTest, givenLiveTbxWhenAckOutlastsFileRetryLimitThenTheSameDescriptorCompletes, HwMatcher::coreUsesAsidTlbInvalidationDescriptor) {
    for (auto streamMode : {mode::tbx, mode::tbxShm, mode::tbxShm3, mode::tbxShm4}) {
        SCOPED_TRACE(streamMode);
        EXPECT_CALL(stream, getStreamMode()).WillRepeatedly(Return(streamMode));
        EXPECT_CALL(stream, writeMMIO(tlbInvalidationDescriptorDword1, 0u, 0xffffffff)).Times(1);
        EXPECT_CALL(stream, writeMMIO(tlbInvalidationDescriptorDword0, invalidateAllMappingsDescriptorDword0, 0xffffffff)).Times(1);
        uint32_t reads = 0;
        EXPECT_CALL(stream, readMMIO(tlbInvalidationDescriptorDword0)).Times(maxAckStatusReads + 1).WillRepeatedly([&](uint32_t) {
            return ++reads > maxAckStatusReads ? 0u : 1u;
        });
        EXPECT_CALL(stream, registerPoll(_, _, _, _, _)).Times(0);
        EXPECT_TRUE(gpu->invalidateAllTLBs(stream, 1));
        ASSERT_TRUE(::testing::Mock::VerifyAndClearExpectations(&stream));
    }
}

HWTEST_F(TlbInvalidationTest, givenAubFileWithLiveTbxWhenAckArrivesOnLastRetryThenPollIsRecordedOnce, HwMatcher::coreUsesAsidTlbInvalidationDescriptor) {
    for (auto streamMode : {mode::aubFileAndTbx, mode::aubFileAndShm, mode::aubFileAndShm4}) {
        SCOPED_TRACE(streamMode);
        EXPECT_CALL(stream, getStreamMode()).WillRepeatedly(Return(streamMode));
        EXPECT_CALL(stream, writeMMIO(tlbInvalidationDescriptorDword1, 0u, 0xffffffff)).Times(1);
        EXPECT_CALL(stream, writeMMIO(tlbInvalidationDescriptorDword0, invalidateAllMappingsDescriptorDword0, 0xffffffff)).Times(1);
        uint32_t reads = 0;
        EXPECT_CALL(stream, readMMIO(tlbInvalidationDescriptorDword0)).Times(maxSocketAckStatusReads).WillRepeatedly([&](uint32_t) {
            return ++reads == maxSocketAckStatusReads ? 0u : 1u;
        });
        EXPECT_CALL(stream, registerPoll(tlbInvalidationDescriptorDword0, 1u, 0u, false, static_cast<uint32_t>(CmdServicesMemTraceRegisterPoll::TimeoutActionValues::Abort))).Times(1);
        EXPECT_TRUE(gpu->invalidateAllTLBs(stream, 1));
        ASSERT_TRUE(::testing::Mock::VerifyAndClearExpectations(&stream));
    }
}

HWTEST_F(TlbInvalidationTest, givenTlbInvalidationDescriptorSupportedAndAckNeverReceivedWhenInvalidatingAllTlbsThenPollingStopsAfterMaxRetries, HwMatcher::coreUsesAsidTlbInvalidationDescriptor) {
    EXPECT_CALL(stream, writeMMIO(_, _, _)).Times(::testing::AnyNumber());
    EXPECT_CALL(stream, readMMIO(tlbInvalidationDescriptorDword0)).Times(maxAckStatusReads).WillRepeatedly(Return(1u));
    EXPECT_CALL(stream, getStreamMode()).WillRepeatedly(Return(mode::aubFile));
    EXPECT_CALL(stream, registerPoll(_, _, _, _, _)).Times(0);

    EXPECT_FALSE(gpu->invalidateAllTLBs(stream, 1));
}

HWTEST_F(TlbInvalidationTest, givenTlbInvalidationDescriptorNotSupportedWhenInvalidatingAllTlbsThenNoMmioIsAccessed, HwMatcher::tlbInvalidationDescriptorNotSupported) {
    EXPECT_CALL(stream, writeMMIO(_, _, _)).Times(0);
    EXPECT_CALL(stream, readMMIO(_)).Times(0);
    EXPECT_CALL(stream, registerPoll(_, _, _, _, _)).Times(0);

    EXPECT_TRUE(gpu->invalidateAllTLBs(stream, 1));
}

HWTEST_F(TlbInvalidationTest, givenTlbInvalidationDescriptorSupportedAndNoRequestedTlbInvalidationWhenInvalidatingRequestedTlbsThenNoMmioIsAccessed, HwMatcher::coreUsesAsidTlbInvalidationDescriptor) {
    EXPECT_CALL(stream, writeMMIO(_, _, _)).Times(0);
    EXPECT_CALL(stream, readMMIO(_)).Times(0);

    gpu->invalidateRequestedTlbs(stream);
}

HWTEST_F(TlbInvalidationTest, givenRequestedTlbInvalidationWhenInvalidatingRequestedTlbsTwiceThenAllTlbsAreInvalidatedOnceOnEveryRequestedDevice, HwMatcher::coreUsesAsidTlbInvalidationDescriptor) {
    constexpr uint32_t devicesCount = 2;
    EXPECT_CALL(stream, getStreamMode()).WillRepeatedly(Return(mode::tbx));
    for (uint32_t device = 0; device < devicesCount; device++) {
        const uint32_t mmioDevice = device * mmioDeviceOffset;
        EXPECT_CALL(stream, writeMMIO(mmioDevice + tlbInvalidationDescriptorDword1, 0u, 0xffffffff)).Times(1);
        EXPECT_CALL(stream, writeMMIO(mmioDevice + tlbInvalidationDescriptorDword0, invalidateAllMappingsDescriptorDword0, 0xffffffff)).Times(1);
        EXPECT_CALL(stream, readMMIO(mmioDevice + tlbInvalidationDescriptorDword0)).WillOnce(Return(0u));
    }

    gpu->requestTlbInvalidation(devicesCount);
    gpu->requestTlbInvalidation(devicesCount);
    gpu->invalidateRequestedTlbs(stream);
    gpu->invalidateRequestedTlbs(stream);
}

HWTEST_F(TlbInvalidationTest, givenRequestedTlbInvalidationAndAckNeverReceivedWhenInvalidatingRequestedTlbsThenRequestIsConsumed, HwMatcher::coreUsesAsidTlbInvalidationDescriptor) {
    EXPECT_CALL(stream, writeMMIO(_, _, _)).Times(::testing::AnyNumber());
    EXPECT_CALL(stream, getStreamMode()).WillRepeatedly(Return(mode::tbx));
    EXPECT_CALL(stream, readMMIO(tlbInvalidationDescriptorDword0)).Times(maxSocketAckStatusReads).WillRepeatedly(Return(1u));

    gpu->requestTlbInvalidation(1);
    gpu->invalidateRequestedTlbs(stream);
    gpu->invalidateRequestedTlbs(stream);
}

HWTEST_F(TlbInvalidationTest, givenTlbInvalidationDescriptorNotSupportedAndRequestedTlbInvalidationWhenInvalidatingRequestedTlbsThenNoMmioIsAccessed, HwMatcher::tlbInvalidationDescriptorNotSupported) {
    EXPECT_CALL(stream, writeMMIO(_, _, _)).Times(0);
    EXPECT_CALL(stream, readMMIO(_)).Times(0);

    gpu->requestTlbInvalidation(1);
    gpu->invalidateRequestedTlbs(stream);
}

namespace {
struct AubManagerTlbInvalidationFixture {
    void setUp(bool enableThrow) {
        aubManager = std::make_unique<MockAubManager>(createGpuFunc(), 1, defaultHBMSizePerDevice, 0u, true, mode::aubFile, SharedMemoryInfo{}, enableThrow);
        aubManager->createMockAubFileStream = true;
        aubManager->initialize();
        stream = aubManager->getMockAubFileStream();
        allowAnyStreamAccess();
    }

    void allowAnyStreamAccess() {
        EXPECT_CALL(*stream, writeMMIO(_, _, _)).Times(::testing::AnyNumber());
        EXPECT_CALL(*stream, readMMIO(_)).WillRepeatedly(Return(0u));
        EXPECT_CALL(*stream, freeMemory(_, _, _)).Times(::testing::AnyNumber());
        EXPECT_CALL(*stream, unmapGpuVa(_, _, _)).Times(::testing::AnyNumber());
        EXPECT_CALL(*stream, mapGpuVa(_, _, _)).Times(::testing::AnyNumber());
        EXPECT_CALL(*stream, registerPoll(_, _, _, _, _)).Times(::testing::AnyNumber());
    }

    HardwareContext *createSubmittedContext() {
        CreateHardwareContext2Params params = {3u, hardwareContextId::invalidContextId};
        auto context = aubManager->createHardwareContext2(params, defaultDevice, defaultEngine, 0);
        context->initialize();
        context->submitBatchBuffer(0x100, false);
        return context;
    }

    void expectAllTlbsInvalidated(uint32_t times) {
        EXPECT_CALL(*stream, writeMMIO(tlbInvalidationDescriptorDword1, 0u, 0xffffffff)).Times(times);
        EXPECT_CALL(*stream, writeMMIO(tlbInvalidationDescriptorDword0, invalidateAllMappingsDescriptorDword0, 0xffffffff)).Times(times);
    }

    void verifyAndAllowAnyStreamAccess() {
        ::testing::Mock::VerifyAndClearExpectations(stream);
        allowAnyStreamAccess();
    }

    std::unique_ptr<MockAubManager> aubManager;
    MockAubFileStream *stream = nullptr;
    uint8_t bytes[0x1000] = {};
};
} // namespace

TEST(AubManagerTlbInvalidation, givenSubmittedContextWhenFreeingMemoryThenNoTlbInvalidationIsWrittenUntilMemoryIsWrittenAndThenAllTlbsAreInvalidatedOnce) {
    TEST_REQUIRES(HwMatcher::coreUsesAsidTlbInvalidationDescriptor(gpu.get()));
    AubManagerTlbInvalidationFixture fixture;
    fixture.setUp(false);
    auto context = fixture.createSubmittedContext();

    fixture.expectAllTlbsInvalidated(0);
    fixture.aubManager->freeMemory(0x1000000, 0x10000);
    fixture.aubManager->freeMemory(0x1010000, 0x10000);
    fixture.verifyAndAllowAnyStreamAccess();

    fixture.expectAllTlbsInvalidated(1);
    fixture.aubManager->writeMemory2({0x1000000, fixture.bytes, sizeof(fixture.bytes), MEMORY_BANK_SYSTEM, 0, 0x1000});
    fixture.aubManager->writeMemory2({0x1010000, fixture.bytes, sizeof(fixture.bytes), MEMORY_BANK_SYSTEM, 0, 0x1000});
    fixture.verifyAndAllowAnyStreamAccess();

    EXPECT_TRUE(fixture.aubManager->releaseHardwareContext(context));
}

TEST(AubManagerTlbInvalidation, givenNoSubmittedContextWhenFreeingMemoryAndWritingMemoryThenTlbIsNotInvalidated) {
    TEST_REQUIRES(HwMatcher::coreUsesAsidTlbInvalidationDescriptor(gpu.get()));
    AubManagerTlbInvalidationFixture fixture;
    fixture.setUp(false);

    fixture.expectAllTlbsInvalidated(0);
    fixture.aubManager->freeMemory(0x1000000, 0x10000);
    fixture.aubManager->writeMemory2({0x1000000, fixture.bytes, sizeof(fixture.bytes), MEMORY_BANK_SYSTEM, 0, 0x1000});
    fixture.verifyAndAllowAnyStreamAccess();
}

TEST(AubManagerTlbInvalidation, givenSubmittedContextAndUnmappedGpuVaWhenMappingGpuVaThenAllTlbsAreInvalidatedBeforeMapping) {
    TEST_REQUIRES(HwMatcher::coreUsesAsidTlbInvalidationDescriptor(gpu.get()));
    AubManagerTlbInvalidationFixture fixture;
    fixture.setUp(false);
    auto context = fixture.createSubmittedContext();

    fixture.expectAllTlbsInvalidated(0);
    EXPECT_TRUE(fixture.aubManager->unmapGpuVa(0x1000000, 0x10000));
    fixture.verifyAndAllowAnyStreamAccess();

    {
        ::testing::InSequence sequence;
        EXPECT_CALL(*fixture.stream, writeMMIO(tlbInvalidationDescriptorDword1, 0u, 0xffffffff)).Times(1);
        EXPECT_CALL(*fixture.stream, writeMMIO(tlbInvalidationDescriptorDword0, invalidateAllMappingsDescriptorDword0, 0xffffffff)).Times(1);
        EXPECT_CALL(*fixture.stream, mapGpuVa(_, _, 0x2000000)).Times(1);
    }
    EXPECT_TRUE(fixture.aubManager->mapGpuVa2(0x2000000, {0x1000000, nullptr, 0x10000, MEMORY_BANK_SYSTEM, 0, 0x1000}));
    fixture.verifyAndAllowAnyStreamAccess();

    EXPECT_TRUE(fixture.aubManager->releaseHardwareContext(context));
}

TEST(AubManagerTlbInvalidation, givenSubmittedContextAndFreedMemoryWhenWritingPageTableEntriesThenAllTlbsAreInvalidatedOnce) {
    TEST_REQUIRES(HwMatcher::coreUsesAsidTlbInvalidationDescriptor(gpu.get()));
    AubManagerTlbInvalidationFixture fixture;
    fixture.setUp(false);
    auto context = fixture.createSubmittedContext();
    fixture.aubManager->freeMemory(0x1000000, 0x10000);
    fixture.verifyAndAllowAnyStreamAccess();

    fixture.expectAllTlbsInvalidated(1);
    std::vector<PageInfo> lastLevelPages;
    fixture.aubManager->writePageTableEntries(0x1000000, 0x1000, MEMORY_BANK_SYSTEM, 0, lastLevelPages, 0x1000);
    fixture.aubManager->writePageTableEntries(0x1001000, 0x1000, MEMORY_BANK_SYSTEM, 0, lastLevelPages, 0x1000);
    fixture.verifyAndAllowAnyStreamAccess();

    EXPECT_TRUE(fixture.aubManager->releaseHardwareContext(context));
}

TEST(AubManagerTlbInvalidation, givenSubmittedContextAndFreedMemoryWhenReservingPhysicalMemoryThenAllTlbsAreInvalidatedOnce) {
    TEST_REQUIRES(HwMatcher::coreUsesAsidTlbInvalidationDescriptor(gpu.get()));
    AubManagerTlbInvalidationFixture fixture;
    fixture.setUp(false);
    auto context = fixture.createSubmittedContext();
    fixture.aubManager->freeMemory(0x1000000, 0x10000);
    fixture.verifyAndAllowAnyStreamAccess();

    fixture.expectAllTlbsInvalidated(1);
    PhysicalAllocationInfo physicalAllocInfo{};
    EXPECT_TRUE(fixture.aubManager->reservePhysicalMemory({0x1000000, nullptr, 0x1000, MEMORY_BANK_SYSTEM, 0, 0x1000}, physicalAllocInfo));
    EXPECT_TRUE(fixture.aubManager->reservePhysicalMemory({0x1001000, nullptr, 0x1000, MEMORY_BANK_SYSTEM, 0, 0x1000}, physicalAllocInfo));
    fixture.verifyAndAllowAnyStreamAccess();

    EXPECT_TRUE(fixture.aubManager->releaseHardwareContext(context));
}

TEST(AubManagerTlbInvalidation, givenSubmittedContextAndFreedMemoryWhenWritingMemoryThroughHardwareContextThenAllTlbsAreInvalidatedOnce) {
    TEST_REQUIRES(HwMatcher::coreUsesAsidTlbInvalidationDescriptor(gpu.get()));
    AubManagerTlbInvalidationFixture fixture;
    fixture.setUp(false);
    auto context = fixture.createSubmittedContext();
    fixture.aubManager->freeMemory(0x1000000, 0x10000);
    fixture.verifyAndAllowAnyStreamAccess();

    fixture.expectAllTlbsInvalidated(1);
    context->writeMemory2({0x1000000, fixture.bytes, sizeof(fixture.bytes), MEMORY_BANK_SYSTEM, 0, 0x1000});
    context->writeMemory2({0x1010000, fixture.bytes, sizeof(fixture.bytes), MEMORY_BANK_SYSTEM, 0, 0x1000});
    fixture.verifyAndAllowAnyStreamAccess();

    EXPECT_TRUE(fixture.aubManager->releaseHardwareContext(context));
}

TEST(AubManagerTlbInvalidation, givenSubmittedContextAndFreedMemoryWhenInitializingNewHardwareContextThenAllTlbsAreInvalidatedOnce) {
    TEST_REQUIRES(HwMatcher::coreUsesAsidTlbInvalidationDescriptor(gpu.get()));
    AubManagerTlbInvalidationFixture fixture;
    fixture.setUp(false);
    auto context = fixture.createSubmittedContext();
    fixture.aubManager->freeMemory(0x1000000, 0x10000);
    fixture.verifyAndAllowAnyStreamAccess();

    CreateHardwareContext2Params params = {5u, hardwareContextId::invalidContextId};
    auto newContext = fixture.aubManager->createHardwareContext2(params, defaultDevice, defaultEngine, 0);
    fixture.expectAllTlbsInvalidated(1);
    newContext->initialize();
    fixture.verifyAndAllowAnyStreamAccess();

    EXPECT_TRUE(fixture.aubManager->releaseHardwareContext(newContext));
    EXPECT_TRUE(fixture.aubManager->releaseHardwareContext(context));
}

TEST(AubManagerTlbInvalidation, givenTlbInvalidationDescriptorNotSupportedAndSubmittedContextWhenFreeingAndWritingMemoryThenInvalidateAllDescriptorIsNotWritten) {
    TEST_REQUIRES(HwMatcher::tlbInvalidationDescriptorNotSupported(gpu.get()));
    AubManagerTlbInvalidationFixture fixture;
    fixture.setUp(false);
    auto context = fixture.createSubmittedContext();

    EXPECT_CALL(*fixture.stream, writeMMIO(tlbInvalidationDescriptorDword0, invalidateAllMappingsDescriptorDword0, _)).Times(0);
    fixture.aubManager->freeMemory(0x1000000, 0x10000);
    fixture.aubManager->writeMemory2({0x1000000, fixture.bytes, sizeof(fixture.bytes), MEMORY_BANK_SYSTEM, 0, 0x1000});
    fixture.verifyAndAllowAnyStreamAccess();

    EXPECT_TRUE(fixture.aubManager->releaseHardwareContext(context));
}

TEST(AubManagerTlbInvalidation, givenThrowOnErrorAndTlbInvalidationAckNeverReceivedWhenWritingMemoryAfterFreeThenAllTlbsAreInvalidatedAndNoErrorIsThrown) {
    TEST_REQUIRES(HwMatcher::coreUsesAsidTlbInvalidationDescriptor(gpu.get()));
    AubManagerTlbInvalidationFixture fixture;
    fixture.setUp(true);
    auto context = fixture.createSubmittedContext();
    fixture.aubManager->freeMemory(0x1000000, 0x10000);
    fixture.verifyAndAllowAnyStreamAccess();

    fixture.expectAllTlbsInvalidated(1);
    EXPECT_CALL(*fixture.stream, readMMIO(tlbInvalidationDescriptorDword0)).Times(maxAckStatusReads).WillRepeatedly(Return(1u));
    EXPECT_CALL(*fixture.stream, registerPoll(tlbInvalidationDescriptorDword0, _, _, _, _)).Times(0);
    EXPECT_NO_THROW(fixture.aubManager->writeMemory2({0x1000000, fixture.bytes, sizeof(fixture.bytes), MEMORY_BANK_SYSTEM, 0, 0x1000}));
    fixture.verifyAndAllowAnyStreamAccess();

    EXPECT_TRUE(fixture.aubManager->releaseHardwareContext(context));
}

TEST(AubManagerTlbInvalidation, givenThrowOnErrorAndTlbInvalidationAckReceivedWhenWritingMemoryAfterFreeThenAllTlbsAreInvalidatedAndAckPollIsRecorded) {
    TEST_REQUIRES(HwMatcher::coreUsesAsidTlbInvalidationDescriptor(gpu.get()));
    AubManagerTlbInvalidationFixture fixture;
    fixture.setUp(true);
    auto context = fixture.createSubmittedContext();
    fixture.aubManager->freeMemory(0x1000000, 0x10000);
    fixture.verifyAndAllowAnyStreamAccess();

    fixture.expectAllTlbsInvalidated(1);
    EXPECT_CALL(*fixture.stream, readMMIO(tlbInvalidationDescriptorDword0)).WillOnce(Return(1u)).WillOnce(Return(0u));
    EXPECT_CALL(*fixture.stream, registerPoll(tlbInvalidationDescriptorDword0, 0b1u, 0u, false, static_cast<uint32_t>(CmdServicesMemTraceRegisterPoll::TimeoutActionValues::Abort))).Times(1);
    EXPECT_NO_THROW(fixture.aubManager->writeMemory2({0x1000000, fixture.bytes, sizeof(fixture.bytes), MEMORY_BANK_SYSTEM, 0, 0x1000}));
    fixture.verifyAndAllowAnyStreamAccess();

    EXPECT_TRUE(fixture.aubManager->releaseHardwareContext(context));
}

TEST(AubManagerTlbInvalidation, givenRequestedTlbInvalidationAndNotInitializedAubManagerWhenReservingPhysicalMemoryThenRequestIsKept) {
    TEST_REQUIRES(HwMatcher::coreUsesAsidTlbInvalidationDescriptor(gpu.get()));
    MockAubManager aubManager(createGpuFunc(), 1, defaultHBMSizePerDevice, 0u, true, mode::aubFile);
    aubManager.physicalAddressAllocator = std::make_unique<PhysicalAddressAllocatorSimple>();
    aubManager.gpu->requestTlbInvalidation(1);

    PhysicalAllocationInfo physicalAllocInfo{};
    EXPECT_TRUE(aubManager.reservePhysicalMemory({0x1000000, nullptr, 0x1000, MEMORY_BANK_SYSTEM, 0, 0x1000}, physicalAllocInfo));

    MockAubStream stream;
    EXPECT_CALL(stream, getStreamMode()).WillRepeatedly(Return(mode::tbx));
    EXPECT_CALL(stream, writeMMIO(_, _, _)).Times(::testing::AnyNumber());
    EXPECT_CALL(stream, readMMIO(tlbInvalidationDescriptorDword0)).WillOnce(Return(0u));
    aubManager.gpu->invalidateRequestedTlbs(stream);
}

TEST(AubManagerTlbInvalidation, givenRequestedTlbInvalidationAndShm4ModeWhenReservingOnlyPhysicalSpaceThenAllTlbsAreInvalidatedOnce) {
    TEST_REQUIRES(HwMatcher::coreUsesAsidTlbInvalidationDescriptor(gpu.get()));
    constexpr size_t bankSize = 0x4000000;
    std::vector<uint8_t *> sysMem(bankSize / 0x1000, nullptr);
    std::vector<uint8_t *> localMem(bankSize / 0x1000, nullptr);
    SharedMemoryInfo sharedMemoryInfo = {reinterpret_cast<uint8_t *>(sysMem.data()), bankSize, reinterpret_cast<uint8_t *>(localMem.data()), bankSize};
    MockAubManager aubManager(createGpuFunc(), 1, bankSize, 0u, false, mode::tbxShm4, sharedMemoryInfo);
    aubManager.initialize();
    auto stream = static_cast<MockReadMMIOTbxShmStream *>(aubManager.streamTbxShm.get());
    ASSERT_NE(nullptr, stream);

    EXPECT_CALL(*stream, readMMIO(tlbInvalidationDescriptorDword0)).WillOnce(Return(0u));
    aubManager.gpu->requestTlbInvalidation(1);
    PhysicalAllocationInfo physicalAllocInfo{};
    EXPECT_TRUE(aubManager.reserveOnlyPhysicalSpace({0x1000000, nullptr, 0x1000, MEMORY_BANK_SYSTEM, 0, 0x1000}, physicalAllocInfo));
    EXPECT_TRUE(aubManager.reserveOnlyPhysicalSpace({0x1001000, nullptr, 0x1000, MEMORY_BANK_SYSTEM, 0, 0x1000}, physicalAllocInfo));
}
