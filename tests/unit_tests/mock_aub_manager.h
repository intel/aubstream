/*
 * Copyright (C) 2022-2026 Intel Corporation
 *
 * SPDX-License-Identifier: MIT
 *
 */

#pragma once
#include "aub_mem_dump/aub_manager_imp.h"
#include "aub_mem_dump/aub_stream.h"
#include "aub_mem_dump/aub_tbx_stream.h"
#include "aub_mem_dump/memory_banks.h"
#include "aubstream/aubstream.h"
#include "tests/unit_tests/mock_aub_stream.h"

#include <string>

namespace aub_stream {

class MockAubManager : public AubManagerImp {
  public:
    using AubManagerImp::AubManagerImp;
    using AubManagerImp::getStream;
    using AubManagerImp::ggtts;
    using AubManagerImp::gpu;
    using AubManagerImp::hwContexts;
    using AubManagerImp::physicalAddressAllocator;
    using AubManagerImp::ppgtts;
    using AubManagerImp::stepping;
    using AubManagerImp::streamAub;
    using AubManagerImp::streamAubTbx;
    using AubManagerImp::streamTbx;
    using AubManagerImp::streamTbxShm;

    MockAubManager(std::unique_ptr<Gpu> gpu, uint32_t devicesCount, uint64_t memoryBankSize, uint32_t stepping, bool localMemorySupported, uint32_t streamMode)
        : AubManagerImp(std::move(gpu), {/* version */ 0, /* Product Family not used*/ 0, devicesCount, memoryBankSize, stepping, localMemorySupported, streamMode, gpuAddressSpace48, {}, {}}) {}

    MockAubManager(std::unique_ptr<Gpu> gpu, uint32_t devicesCount, uint64_t memoryBankSize, uint32_t stepping, bool localMemorySupported, uint32_t streamMode, const SharedMemoryInfo &sharedMemoryInfo)
        : AubManagerImp(std::move(gpu), {/* version */ 0, /* Product Family not used*/ 0, devicesCount, memoryBankSize, stepping, localMemorySupported, streamMode, gpuAddressSpace48, sharedMemoryInfo, {}}) {}

    MockAubManager(std::unique_ptr<Gpu> gpu, uint32_t devicesCount, uint64_t memoryBankSize, uint32_t stepping, bool localMemorySupported, uint32_t streamMode, const SharedMemoryInfo &sharedMemoryInfo, bool enableThrow)
        : AubManagerImp(std::move(gpu), {/* version */ 0, /* Product Family not used*/ 0, devicesCount, memoryBankSize, stepping, localMemorySupported, streamMode, gpuAddressSpace48, sharedMemoryInfo, enableThrow}) {}

    virtual void createStream() override {
        if (streamCreated) {
            return;
        }

        if (createMockAubFileStream && streamMode == aub_stream::mode::aubFile) {
            mockAubFileStream = new MockAubFileStream();
            streamAub.reset(mockAubFileStream);
        } else if (streamMode == aub_stream::mode::tbx) {
            streamTbx = std::make_unique<MockReadMMIOTbxStream>();
            setL3FuseReadExpectations(*static_cast<MockReadMMIOTbxStream *>(streamTbx.get()));
        } else if (streamMode == aub_stream::mode::tbxShm || streamMode == aub_stream::mode::tbxShm3 || streamMode == aub_stream::mode::tbxShm4) {
            streamTbxShm = std::make_unique<MockReadMMIOTbxShmStream>(streamMode);
            setL3FuseReadExpectations(*static_cast<MockReadMMIOTbxShmStream *>(streamTbxShm.get()));
        } else if (streamMode == aub_stream::mode::aubFileAndTbx) {
            streamTbx = std::make_unique<MockReadMMIOTbxStream>();
            streamAub = std::make_unique<AubFileStream>();
            streamAubTbx = std::make_unique<AubTbxStream>(*streamAub, *streamTbx);
            setL3FuseReadExpectations(*static_cast<MockReadMMIOTbxStream *>(streamTbx.get()));
        } else {
            AubManagerImp::createStream();
        }
        streamCreated = true;
    }

    template <typename MockReadMMIOStreamT>
    void setL3FuseReadExpectations(MockReadMMIOStreamT &stream) const {
        uint32_t localMemDevicesCount = 0;
        for (uint32_t i = 0; i < devicesCount; i++) {
            localMemDevicesCount += gpu->isMemorySupported(MEMORY_BANK_0 << i, 0x10000) ? 1 : 0;
        }
        for (uint32_t l3FuseRegister : {0x9118u, 0x9130u}) {
            if (localMemDevicesCount == 0) {
                EXPECT_CALL(stream, readMMIO(l3FuseRegister)).Times(0);
            } else {
                ON_CALL(stream, readMMIO(l3FuseRegister)).WillByDefault(::testing::Return(0x10000));
            }
        }
    }

    MockAubFileStream *getMockAubFileStream() const {
        return mockAubFileStream;
    }
    bool createMockAubFileStream = false;
    MockAubFileStream *mockAubFileStream = nullptr;
    bool streamCreated = false;
};

} // namespace aub_stream
