/*
 * Copyright (C) 2026 Intel Corporation
 *
 * SPDX-License-Identifier: MIT
 *
 */

#include "aub_mem_dump/tbx_connection_imp.h"
#include "aub_mem_dump/settings.h"
#include "aub_mem_dump/tbx_sockets.h"

namespace aub_stream {

TbxConnection *TbxConnection::create(const TbxConnectionOptions &options) {
    if (options.host.empty()) {
        return nullptr;
    }

    std::unique_ptr<Settings> settings;
    struct GlobalSettingsRestore {
        Settings *previous = globalSettings;
        ~GlobalSettingsRestore() { globalSettings = previous; }
        GlobalSettingsRestore() = default;
        GlobalSettingsRestore(const GlobalSettingsRestore &) = delete;
        GlobalSettingsRestore &operator=(const GlobalSettingsRestore &) = delete;
        GlobalSettingsRestore(GlobalSettingsRestore &&) = delete;
        GlobalSettingsRestore &operator=(GlobalSettingsRestore &&) = delete;
    };
    GlobalSettingsRestore globalSettingsRestore;

    if (globalSettings == nullptr) {
        settings = std::make_unique<Settings>();
        globalSettings = settings.get();
    }

    auto connection = std::make_unique<TbxConnectionImp>(TbxSockets::create());
    TbxConnection *result = nullptr;

    if (connection->getSocket()->init(options.host, options.port, options.frontdoor)) {
        result = connection.release();
    }

    return result;
}

TbxConnectionImp::TbxConnectionImp(TbxSockets *socket) : socket(socket) {
}

TbxConnectionImp::~TbxConnectionImp() {
    socket->close();
}

bool TbxConnectionImp::readMMIO(uint32_t offset, uint32_t &value) {
    return socket->readMMIO(offset, &value);
}

TbxSockets *TbxConnectionImp::getSocket() const {
    return socket.get();
}

} // namespace aub_stream
