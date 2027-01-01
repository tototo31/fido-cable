/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <string>

namespace fido {

// Serves CTAP CBOR for the cap card on a private Unix socket.
// The Python helper connects here because it cannot share the ST25R SPI bus.
class St25rCtapProxy {
public:
    static St25rCtapProxy& instance();

    bool start(std::string& error);
    void stop();
    bool running() const;
    const std::string& socket_path() const;

private:
    St25rCtapProxy() = default;
    std::string socket_path_;
    bool running_{false};
};

}  // namespace fido
