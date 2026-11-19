/*
 * Copyright (C) 2026 Intel Corporation
 *
 * SPDX-License-Identifier: MIT
 *
 */

#include "aub_mem_dump/options.h"
#include "aub_mem_dump/settings.h"
#include "aub_mem_dump/tbx_connection_imp.h"
#include "aubstream/tbx_connection.h"
#include "tests/mock_os_calls.h"
#include "tests/unit_tests/mock_tbx_socket.h"
#include "tests/variable_backup.h"

#include "gmock/gmock.h"

#include <memory>

TEST(TbxConnectionTest, givenTbxConnectionWhenItIsDestroyedThenItsSocketIsClosedOnceAndDeleted) {
    using namespace aub_stream;
    using ::testing::NiceMock;
    uint32_t destructorCount = 0;
    auto socket = new NiceMock<MockTbxConnectionSocket>(destructorCount);
    EXPECT_CALL(*socket, close()).Times(1);
    auto connection = std::make_unique<TbxConnectionImp>(socket);

    EXPECT_EQ(0u, destructorCount);

    connection.reset();

    EXPECT_EQ(1u, destructorCount);
}

TEST(TbxConnectionTest, givenConnectedTbxConnectionWhenReadingMmioThenValueFromServerAndTrueAreReturned) {
    using namespace aub_stream;
    using ::testing::_;
    using ::testing::DoAll;
    using ::testing::NiceMock;
    using ::testing::Return;
    using ::testing::SetArgPointee;
    uint32_t destructorCount = 0;
    auto socket = new NiceMock<MockTbxConnectionSocket>(destructorCount);
    EXPECT_CALL(*socket, readMMIO(0xD8C, _)).Times(1).WillOnce(DoAll(SetArgPointee<1>(0x12345678u), Return(true)));
    TbxConnectionImp connection(socket);

    uint32_t value = 0;
    EXPECT_TRUE(connection.readMMIO(0xD8C, value));
    EXPECT_EQ(0x12345678u, value);
}

TEST(TbxConnectionTest, givenFailingMmioReadWhenReadingMmioThenFalseIsReturned) {
    using namespace aub_stream;
    using ::testing::_;
    using ::testing::NiceMock;
    using ::testing::Return;
    uint32_t destructorCount = 0;
    auto socket = new NiceMock<MockTbxConnectionSocket>(destructorCount);
    ON_CALL(*socket, readMMIO(0xD8C, _)).WillByDefault(Return(false));
    TbxConnectionImp connection(socket);

    uint32_t value = 0;
    EXPECT_FALSE(connection.readMMIO(0xD8C, value));
}

TEST(TbxConnectionTest, givenNoGlobalSettingsWhenTbxConnectionIsCreatedThenConnectionIsReturnedAndGlobalSettingsAndTbxGlobalsAreUnchanged) {
    using namespace aub_stream;
    VariableBackup<std::unordered_map<std::string, std::string>> environmentStringsBackup(&mock_os_calls::environmentStrings);
    mock_os_calls::environmentStrings["AUBSTREAM_TbxConnectionDelayInSeconds"] = "0";
    VariableBackup<Settings *> globalSettingsBackup(&globalSettings, nullptr);
    auto serverIpBefore = tbxServerIp;
    auto serverPortBefore = tbxServerPort;
    auto frontdoorModeBefore = tbxFrontdoorMode;

    std::unique_ptr<TbxConnection> connection(TbxConnection::create({"192.168.1.10", 1234, false}));

    EXPECT_NE(nullptr, connection);
    EXPECT_EQ(nullptr, globalSettings);
    EXPECT_EQ(serverIpBefore, tbxServerIp);
    EXPECT_EQ(serverPortBefore, tbxServerPort);
    EXPECT_EQ(frontdoorModeBefore, tbxFrontdoorMode);
}

TEST(TbxConnectionTest, givenGlobalSettingsWhenTbxConnectionIsCreatedThenConnectionIsReturnedAndGlobalSettingsAreUnchanged) {
    using namespace aub_stream;
    Settings settings;
    settings.TbxConnectionDelayInSeconds.set(0);
    VariableBackup<Settings *> globalSettingsBackup(&globalSettings, &settings);

    std::unique_ptr<TbxConnection> connection(TbxConnection::create({"192.168.1.10", 1234, false}));

    EXPECT_NE(nullptr, connection);
    EXPECT_EQ(&settings, globalSettings);
}

TEST(TbxConnectionTest, givenNoGlobalSettingsAndEmptyHostWhenTbxConnectionIsCreatedThenNullptrIsReturnedAndGlobalSettingsAreUnset) {
    using namespace aub_stream;
    VariableBackup<Settings *> globalSettingsBackup(&globalSettings, nullptr);

    std::unique_ptr<TbxConnection> connection(TbxConnection::create({"", 1234, false}));

    EXPECT_EQ(nullptr, connection);
    EXPECT_EQ(nullptr, globalSettings);
}
