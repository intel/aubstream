/*
 * Copyright (C) 2026 Intel Corporation
 *
 * SPDX-License-Identifier: MIT
 *
 */

#pragma once
#include "aubstream/tbx_connection.h"
#include <memory>

namespace aub_stream {

class TbxSockets;

class TbxConnectionImp : public TbxConnection {
  public:
    explicit TbxConnectionImp(TbxSockets *socket);
    ~TbxConnectionImp() override;

    TbxConnectionImp(const TbxConnectionImp &) = delete;
    TbxConnectionImp &operator=(const TbxConnectionImp &) = delete;
    TbxConnectionImp(TbxConnectionImp &&) = delete;
    TbxConnectionImp &operator=(TbxConnectionImp &&) = delete;

    bool readMMIO(uint32_t offset, uint32_t &value) override;

    TbxSockets *getSocket() const;

  protected:
    std::unique_ptr<TbxSockets> socket;
};

} // namespace aub_stream
