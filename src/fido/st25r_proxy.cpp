/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "st25r_proxy.h"

#include "ctap_st25r.h"

#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>

#if !USE_DESKTOP
#include <sys/socket.h>
#include <sys/un.h>
#endif

namespace fido {
namespace {

#if !USE_DESKTOP
bool write_all(int fd, const uint8_t* data, size_t len) {
    size_t offset = 0;
    while (offset < len) {
        const ssize_t n = ::write(fd, data + offset, len - offset);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        offset += static_cast<size_t>(n);
    }
    return true;
}

bool read_all(int fd, uint8_t* data, size_t len) {
    size_t offset = 0;
    while (offset < len) {
        const ssize_t n = ::read(fd, data + offset, len - offset);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (n == 0) {
            return false;
        }
        offset += static_cast<size_t>(n);
    }
    return true;
}

uint32_t read_be32(const uint8_t* data) {
    return (static_cast<uint32_t>(data[0]) << 24) | (static_cast<uint32_t>(data[1]) << 16) |
           (static_cast<uint32_t>(data[2]) << 8) | static_cast<uint32_t>(data[3]);
}

void write_be32(uint8_t* data, uint32_t value) {
    data[0] = static_cast<uint8_t>((value >> 24) & 0xFF);
    data[1] = static_cast<uint8_t>((value >> 16) & 0xFF);
    data[2] = static_cast<uint8_t>((value >> 8) & 0xFF);
    data[3] = static_cast<uint8_t>(value & 0xFF);
}
#endif

}  // namespace

struct ProxyState {
    std::mutex mutex;
    std::thread thread;
    std::atomic<bool> stop{false};
    int listen_fd{-1};
    CtapSt25rDevice device;
};

ProxyState& state() {
    static ProxyState proxy;
    return proxy;
}

St25rCtapProxy& St25rCtapProxy::instance() {
    static St25rCtapProxy proxy;
    return proxy;
}

bool St25rCtapProxy::running() const {
    return running_;
}

const std::string& St25rCtapProxy::socket_path() const {
    return socket_path_;
}

#if USE_DESKTOP

bool St25rCtapProxy::start(std::string& error) {
    error = "ST25R cap unavailable";
    return false;
}

void St25rCtapProxy::stop() {
    running_ = false;
    socket_path_.clear();
}

#else

bool St25rCtapProxy::start(std::string& error) {
    stop();
    auto& proxy = state();
    if (!proxy.device.open(error)) {
        return false;
    }

    socket_path_ = "/tmp/fido-cable-st25r-" + std::to_string(::getpid()) + ".sock";
    ::unlink(socket_path_.c_str());

    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        proxy.device.close();
        error = "ST25R proxy socket failed";
        return false;
    }
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", socket_path_.c_str());
    if (::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || ::listen(fd, 1) != 0) {
        ::close(fd);
        proxy.device.close();
        error = "ST25R proxy bind failed";
        return false;
    }

    proxy.listen_fd = fd;
    proxy.stop = false;
    proxy.thread = std::thread([this]() {
        auto& proxy = state();
        while (!proxy.stop) {
            const int client = ::accept(proxy.listen_fd, nullptr, nullptr);
            if (client < 0) {
                if (proxy.stop) {
                    break;
                }
                continue;
            }
            while (!proxy.stop) {
                uint8_t header[4];
                if (!read_all(client, header, 4)) {
                    break;
                }
                const uint32_t length = read_be32(header);
                if (length == 0 || length > 65536) {
                    break;
                }
                std::vector<uint8_t> request(length);
                if (!read_all(client, request.data(), request.size())) {
                    break;
                }
                std::vector<uint8_t> response;
                std::string cbor_error;
                uint32_t status = 0;
                if (!proxy.device.cbor(request, response, cbor_error)) {
                    status = 1;
                    response.assign(cbor_error.begin(), cbor_error.end());
                }
                uint8_t reply[8];
                write_be32(reply, status);
                write_be32(reply + 4, static_cast<uint32_t>(response.size()));
                if (!write_all(client, reply, 8) ||
                    (!response.empty() && !write_all(client, response.data(), response.size()))) {
                    break;
                }
            }
            ::close(client);
        }
    });
    running_ = true;
    error.clear();
    return true;
}

void St25rCtapProxy::stop() {
    auto& proxy = state();
    proxy.stop = true;
    if (proxy.listen_fd >= 0) {
        ::shutdown(proxy.listen_fd, SHUT_RDWR);
        ::close(proxy.listen_fd);
        proxy.listen_fd = -1;
    }
    if (proxy.thread.joinable()) {
        proxy.thread.join();
    }
    proxy.device.close();
    if (!socket_path_.empty()) {
        ::unlink(socket_path_.c_str());
    }
    socket_path_.clear();
    running_ = false;
}

#endif

}  // namespace fido
