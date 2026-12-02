/*
 * Copyright (C) 2026 Intel Corporation
 *
 * SPDX-License-Identifier: MIT
 *
 */

#include "aub_mem_dump/tbx_connection_imp.h"
#include "aubstream/aub_manager.h"
#include "aubstream/aubstream.h"

#include "test_defaults.h"
#include "tests/unit_tests/mock_tbx_socket.h"

#include "test.h"

namespace aub_stream {

struct AubManagerTbxConnectionTest : public ::testing::Test {
    void SetUp() override {
        options.version = 1;
        options.productFamily = static_cast<uint32_t>(gpu->productFamily);
        options.devicesCount = defaultDeviceCount;
        options.memoryBankSize = defaultHBMSizePerDevice;
        options.stepping = defaultStepping;
        options.localMemorySupported = true;
        options.mode = mode::tbx;
        options.gpuAddressSpace = maxNBitValue(48);
    }

    ::testing::NiceMock<MockTbxConnectionSocket> *createSocket() {
        using ::testing::_;
        using ::testing::DoAll;
        using ::testing::NiceMock;
        using ::testing::Return;
        using ::testing::SetArgPointee;
        destructorCount = 0;
        auto socket = new NiceMock<MockTbxConnectionSocket>(destructorCount);
        ON_CALL(*socket, init(_, _, _)).WillByDefault(Return(true));
        ON_CALL(*socket, writeMMIO(_, _)).WillByDefault(Return(true));
        ON_CALL(*socket, readMMIO(_, _)).WillByDefault(DoAll(SetArgPointee<1>(0x10000u), Return(true)));
        ON_CALL(*socket, readMMIO(0xD8C, _)).WillByDefault(DoAll(SetArgPointee<1>(0x12345678u), Return(true)));
        return socket;
    }

    AubManagerOptions options{};
    uint32_t destructorCount = 0;
};

TEST_F(AubManagerTbxConnectionTest, givenTbxConnectionWhenAubManagerIsCreatedInTbxModeThenItUsesConnectionSocketAndTakesOwnershipOfConnection) {
    using ::testing::_;
    using ::testing::AtLeast;
    for (uint32_t aubMode : {mode::tbx, mode::aubFileAndTbx}) {
        SCOPED_TRACE(::testing::Message() << "mode " << aubMode);
        options.mode = aubMode;
        auto socket = createSocket();
        EXPECT_CALL(*socket, init(_, _, _)).Times(0);
        EXPECT_CALL(*socket, writeMMIO(_, _)).Times(AtLeast(1));
        auto connection = new TbxConnectionImp(socket);

        auto aubManager = AubManager::create(options, connection);

        ASSERT_NE(nullptr, aubManager);
        EXPECT_EQ(0x12345678u, aubManager->readMMIO(0xD8C));
        EXPECT_EQ(0u, destructorCount);

        delete aubManager;
        EXPECT_EQ(1u, destructorCount);
    }
}

TEST_F(AubManagerTbxConnectionTest, givenTbxConnectionAndModeOtherThanTbxWhenAubManagerIsCreatedThenNullptrIsReturnedAndConnectionStaysWithCaller) {
    for (uint32_t aubMode : {mode::aubFile, mode::tbxShm, mode::tbxShm3, mode::tbxShm4, mode::null}) {
        SCOPED_TRACE(::testing::Message() << "mode " << aubMode);
        options.mode = aubMode;
        auto socket = createSocket();
        auto connection = new TbxConnectionImp(socket);

        std::unique_ptr<AubManager> aubManager(AubManager::create(options, connection));

        EXPECT_EQ(nullptr, aubManager);
        EXPECT_EQ(0u, destructorCount);

        delete connection;
        EXPECT_EQ(1u, destructorCount);
    }
}

TEST_F(AubManagerTbxConnectionTest, givenTbxConnectionWhenAubManagerCreationFailsThenNullptrIsReturnedAndConnectionStaysWithCaller) {
    options.productFamily = static_cast<uint32_t>(ProductFamily::MaxProduct);
    auto socket = createSocket();
    auto connection = new TbxConnectionImp(socket);

    std::unique_ptr<AubManager> aubManager(AubManager::create(options, connection));

    EXPECT_EQ(nullptr, aubManager);
    EXPECT_EQ(0u, destructorCount);
    delete connection;
    EXPECT_EQ(1u, destructorCount);

    options.productFamily = static_cast<uint32_t>(gpu->productFamily);
    options.dataStolenMemorySize = defaultHBMSizePerDevice;
    socket = createSocket();
    connection = new TbxConnectionImp(socket);

    aubManager.reset(AubManager::create(options, connection));

    EXPECT_EQ(nullptr, aubManager);
    EXPECT_EQ(0u, destructorCount);
    delete connection;
    EXPECT_EQ(1u, destructorCount);
}

} // namespace aub_stream
