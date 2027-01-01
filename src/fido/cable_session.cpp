#include "cable_session.h"

#include "ctap2.h"
#include "ctap_pcsc.h"
#include "ctap_st25r.h"
#include "st25r_proxy.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <signal.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {
// Match LVGL keypad codes used by the app input layer.
constexpr uint32_t kKeyEnter = 10;      // LV_KEY_ENTER
constexpr uint32_t kKeyEsc = 27;        // LV_KEY_ESC
constexpr uint32_t kKeyBackspace = 8;   // LV_KEY_BACKSPACE
constexpr uint32_t kKeyDel = 127;       // LV_KEY_DEL

void secure_clear_string(std::string& value) {
    if (!value.empty()) {
        explicit_bzero(value.data(), value.size());
        value.clear();
        value.shrink_to_fit();
    }
}

void scrub_legacy_plaintext_pin_files() {
    namespace fs = std::filesystem;
    std::vector<fs::path> candidates = {
        "/run/fido-cable/pin",
        "/tmp/fido-bt-pin",
        "/tmp/fido-cable-pin",
    };
    if (const char* pin_file = std::getenv("FIDO_PIN_FILE"); pin_file && pin_file[0] != '\0') {
        candidates.emplace_back(pin_file);
    }
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && xdg[0] != '\0') {
        candidates.emplace_back(fs::path(xdg) / "fido-cable" / "pin");
    }
    if (const char* home = std::getenv("HOME"); home && home[0] != '\0') {
        candidates.emplace_back(fs::path(home) / ".config" / "fido-cable" / "pin");
    }
    for (const auto& path : candidates) {
        std::error_code ec;
        if (!fs::is_regular_file(path, ec)) {
            continue;
        }
        const auto size = fs::file_size(path, ec);
        if (!ec && size > 0 && size < 4096) {
            std::fstream out(path, std::ios::in | std::ios::out | std::ios::binary);
            if (out) {
                std::string zeros(static_cast<size_t>(size), '\0');
                out.write(zeros.data(), static_cast<std::streamsize>(zeros.size()));
                out.flush();
            }
        }
        fs::remove(path, ec);
    }
}
} // namespace

namespace fido {
namespace {

namespace fs = std::filesystem;

std::string find_cable_auth_script() {
    const char* env = std::getenv("FIDO_CABLE_AUTH");
    if (env && env[0] != '\0' && fs::exists(env)) {
        return env;
    }
    // The packaged helper wins. A stale copy under ~/.local/share used to hide package updates.
    const char* candidates[] = {
        "/usr/share/fido-cable/cable-auth/main.py",
        "/usr/local/share/fido-cable/cable-auth/main.py",
    };
    for (const char* path : candidates) {
        if (fs::exists(path)) {
            return path;
        }
    }
    if (const char* home = std::getenv("HOME"); home && home[0] != '\0') {
        const fs::path local = fs::path(home) / ".local/share/fido-cable/cable-auth/main.py";
        if (fs::exists(local)) {
            return local.string();
        }
    }
    // Dev tree relative to cwd.
    if (fs::exists("tools/cable-auth/main.py")) {
        return fs::absolute("tools/cable-auth/main.py").string();
    }
    return {};
}

} // namespace

CableSession::CableSession() = default;

CableSession::~CableSession() {
    stop();
}

void CableSession::set_status_callback(StatusCallback cb) {
    std::lock_guard lock(mutex_);
    status_cb_ = std::move(cb);
}

void CableSession::set_allow_mock(bool allow) {
    allow_mock_ = allow;
}

CableState CableSession::state() const {
    std::lock_guard lock(mutex_);
    return state_;
}

std::string CableSession::status_text() const {
    std::lock_guard lock(mutex_);
    return status_;
}

bool CableSession::running() const {
    return running_;
}

bool CableSession::awaiting_pin() const {
    std::lock_guard lock(mutex_);
    return awaiting_pin_;
}

int CableSession::pin_length() const {
    std::lock_guard lock(mutex_);
    if (!awaiting_pin_) {
        return -1;
    }
    return static_cast<int>(pin_buffer_.size());
}

void CableSession::clear_pin_buffer() {
    std::lock_guard lock(mutex_);
    secure_clear_string(pin_buffer_);
}

void CableSession::set_awaiting_pin(bool awaiting) {
    std::lock_guard lock(mutex_);
    if (awaiting_pin_ == awaiting) {
        return;
    }
    awaiting_pin_ = awaiting;
    if (!awaiting) {
        secure_clear_string(pin_buffer_);
    }
}

void CableSession::refresh_pin_status() {
    std::string masked;
    {
        std::lock_guard lock(mutex_);
        masked.assign(pin_buffer_.size(), '*');
    }
    if (masked.empty()) {
        set_state(CableState::Proxying, "Type USB key PIN, Enter");
    } else {
        set_state(CableState::Proxying, "PIN " + masked + "  (Enter)");
    }
}

bool CableSession::send_pin_to_helper(std::string& pin) {
    if (helper_pin_write_fd_ < 0) {
        secure_clear_string(pin);
        return false;
    }
    // One line per unlock attempt; helper reads until '\n'.
    pin.push_back('\n');
    const char* data = pin.data();
    size_t remaining = pin.size();
    while (remaining > 0) {
        const ssize_t n = ::write(helper_pin_write_fd_, data, remaining);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            secure_clear_string(pin);
            return false;
        }
        data += n;
        remaining -= static_cast<size_t>(n);
    }
    secure_clear_string(pin);
    return true;
}

bool CableSession::submit_pin_buffer() {
    std::string pin;
    {
        std::lock_guard lock(mutex_);
        pin.swap(pin_buffer_);
    }
    if (pin.empty()) {
        set_state(CableState::Proxying, "Type USB key PIN, Enter");
        return true;
    }
    if (!send_pin_to_helper(pin)) {
        secure_clear_string(pin);
        set_state(CableState::Failed, "PIN pipe unavailable");
        return true;
    }
    set_awaiting_pin(false);
    set_state(CableState::Proxying, "PIN submitted — unlocking key");
    return true;
}

bool CableSession::handle_pin_key(uint32_t key) {
    if (!awaiting_pin()) {
        return false;
    }
    if (key == kKeyEnter || key == '\r' || key == '\n') {
        return submit_pin_buffer();
    }
    if (key == kKeyEsc) {
        // Non-empty PIN: clear digits only. Empty PIN: let ESC cancel the session.
        bool had_digits = false;
        {
            std::lock_guard lock(mutex_);
            had_digits = !pin_buffer_.empty();
        }
        if (had_digits) {
            clear_pin_buffer();
            refresh_pin_status();
            return true;
        }
        return false;
    }
    if (key == kKeyBackspace || key == kKeyDel) {
        {
            std::lock_guard lock(mutex_);
            if (!pin_buffer_.empty()) {
                pin_buffer_.pop_back();
            }
        }
        refresh_pin_status();
        return true;
    }
    if (key >= 0x20 && key <= 0x7e) {
        const char ch = static_cast<char>(key);
        {
            std::lock_guard lock(mutex_);
            if (pin_buffer_.size() < 63) {
                pin_buffer_.push_back(ch);
            }
        }
        refresh_pin_status();
        return true;
    }
    return false;
}

void CableSession::set_state(CableState state, const std::string& status) {
    StatusCallback cb;
    CableState applied = state;
    std::string applied_status = status;
    {
        std::lock_guard lock(mutex_);
        // Terminal failures stick until the session is stopped/restarted so a
        // later "Session complete" / advert line cannot hide the real error.
        if (state_ == CableState::Failed && state != CableState::Failed &&
            state != CableState::Idle) {
            return;
        }
        state_ = state;
        status_ = status;
        applied = state_;
        applied_status = status_;
        cb = status_cb_;
    }
    if (cb) {
        cb(applied, applied_status);
    }
}

bool CableSession::start(const QrPayload& qr, const HidDeviceInfo& key, std::string& error) {
    if (running_) {
        error = "session already running";
        return false;
    }
    stop_ = false;
    running_ = true;
    qr_ = qr;
    worker_ = std::thread(&CableSession::worker_main, this, qr, key);
    return true;
}

void CableSession::stop_helper() {
    if (helper_pid_ > 0) {
        kill(helper_pid_, SIGTERM);
        // Give it a moment, then hard-kill if needed.
        for (int i = 0; i < 20; ++i) {
            const int waited = waitpid(helper_pid_, nullptr, WNOHANG);
            if (waited == helper_pid_ || (waited < 0 && errno == ECHILD)) {
                helper_pid_ = -1;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        if (helper_pid_ > 0) {
            kill(helper_pid_, SIGKILL);
            waitpid(helper_pid_, nullptr, 0);
            helper_pid_ = -1;
        }
    }
    if (helper_stdout_fd_ >= 0) {
        ::close(helper_stdout_fd_);
        helper_stdout_fd_ = -1;
    }
    if (helper_pin_write_fd_ >= 0) {
        ::close(helper_pin_write_fd_);
        helper_pin_write_fd_ = -1;
    }
}

void CableSession::stop() {
    stop_ = true;
    stop_helper();
    if (worker_.joinable()) {
        worker_.join();
    }
    St25rCtapProxy::instance().stop();
    running_ = false;
    device_.close();
    set_awaiting_pin(false);
    clear_pin_buffer();
    scrub_legacy_plaintext_pin_files();
    set_state(CableState::Idle, "Idle");
}

bool CableSession::proxy_request(CtapHidDevice& device,
                                 const std::vector<uint8_t>& request,
                                 std::vector<uint8_t>& response,
                                 std::string& error) {
    set_state(CableState::Proxying, "Proxying CTAP2 to key");
    return proxy_ctap2_cbor(device, request, response, error);
}

bool CableSession::mock_inject_get_info(std::string& error) {
    if (!running_) {
        error = "session not active";
        return false;
    }
    GetInfoResult info;
    {
        std::lock_guard lock(device_mutex_);
        if (!device_.is_open()) {
            error = "USB key not open (live caBLE owns the key)";
            return false;
        }
        if (!authenticator_get_info(device_, info, error)) {
            set_state(CableState::Failed, error);
            return false;
        }
    }
    set_state(CableState::Completed, "Proxied getInfo: " + info.summary);
    return true;
}

bool CableSession::spawn_live_helper(const QrPayload& qr, const HidDeviceInfo& key, std::string& error) {
    const std::string script = find_cable_auth_script();
    if (script.empty()) {
        error = "cable-auth helper missing";
        return false;
    }
    if (qr.raw_uri.empty()) {
        error = "QR URI missing";
        return false;
    }

    scrub_legacy_plaintext_pin_files();

    int pipefd[2] = {-1, -1};
    int pinfd[2] = {-1, -1};
    if (pipe(pipefd) != 0) {
        error = "pipe failed";
        return false;
    }
    if (pipe(pinfd) != 0) {
        ::close(pipefd[0]);
        ::close(pipefd[1]);
        error = "PIN pipe failed";
        return false;
    }

    const pid_t pid = fork();
    if (pid < 0) {
        ::close(pipefd[0]);
        ::close(pipefd[1]);
        ::close(pinfd[0]);
        ::close(pinfd[1]);
        error = "fork failed";
        return false;
    }

    if (pid == 0) {
        ::close(pipefd[0]);
        ::close(pinfd[1]);
        dup2(pipefd[1], STDOUT_FILENO);
        dup2(pipefd[1], STDERR_FILENO);
        ::close(pipefd[1]);

        // Child: run python helper; do not keep parent's fds.
        const char* python = "/usr/bin/python3";
        std::vector<char*> argv;
        argv.push_back(const_cast<char*>(python));
        argv.push_back(const_cast<char*>(script.c_str()));
        argv.push_back(const_cast<char*>("--usb"));
        argv.push_back(const_cast<char*>("--tunnel-server"));
        argv.push_back(const_cast<char*>("google"));
        argv.push_back(const_cast<char*>(qr.raw_uri.c_str()));
        argv.push_back(nullptr);

        // Prefer the selected hidraw, PC/SC reader, or the ST25R cap proxy socket.
        unsetenv("FIDO_USB_PATH");
        unsetenv("FIDO_PCSC_READER");
        unsetenv("FIDO_ST25R_SOCK");
        if (is_st25r_path(key.path)) {
            const std::string sock = St25rCtapProxy::instance().socket_path();
            if (!sock.empty()) {
                setenv("FIDO_ST25R_SOCK", sock.c_str(), 1);
            }
        } else if (is_pcsc_path(key.path)) {
            const std::string reader = pcsc_reader_from_path(key.path);
            if (!reader.empty()) {
                setenv("FIDO_PCSC_READER", reader.c_str(), 1);
            }
        } else if (!key.path.empty() && key.path.rfind("/dev/", 0) == 0) {
            setenv("FIDO_USB_PATH", key.path.c_str(), 1);
        }
        // PIN is delivered only over this private pipe (never env/files).
        unsetenv("FIDO_PIN");
        unsetenv("FIDO_PIN_FILE");
        const std::string pin_fd_env = std::to_string(pinfd[0]);
        setenv("FIDO_PIN_FD", pin_fd_env.c_str(), 1);
        setenv("PYTHONUNBUFFERED", "1", 1);

        execv(python, argv.data());
        _exit(127);
    }

    ::close(pipefd[1]);
    ::close(pinfd[0]);
    helper_pid_ = pid;
    helper_stdout_fd_ = pipefd[0];
    helper_pin_write_fd_ = pinfd[1];
    const int flags = fcntl(helper_stdout_fd_, F_GETFL, 0);
    if (flags >= 0) {
        fcntl(helper_stdout_fd_, F_SETFL, flags | O_NONBLOCK);
    }
    return true;
}

void CableSession::pump_helper_output() {
    if (helper_stdout_fd_ < 0) {
        return;
    }
    char buf[512];
    while (true) {
        const ssize_t n = ::read(helper_stdout_fd_, buf, sizeof(buf) - 1);
        if (n <= 0) {
            break;
        }
        buf[n] = '\0';
        helper_log_.append(buf, static_cast<size_t>(n));

        std::string& log = helper_log_;
        size_t start = 0;
        while (true) {
            const size_t nl = log.find('\n', start);
            if (nl == std::string::npos) {
                break;
            }
            std::string line = log.substr(start, nl - start);
            start = nl + 1;
            if (line.empty()) {
                continue;
            }
            const char* levels[] = {"INFO: ", "ERROR: ", "WARNING: ", "DEBUG: "};
            for (const char* prefix : levels) {
                const size_t len = std::strlen(prefix);
                if (line.rfind(prefix, 0) == 0) {
                    line = line.substr(len);
                    break;
                }
            }

            // Skip pretty-printed CBOR / JSON dump lines ("  }", "  {", hex, ----).
            if (line[0] == ' ' || line[0] == '\t' || line[0] == '-' || line[0] == '{' ||
                line[0] == '}' || line[0] == '[' || line[0] == ']' || line[0] == '"') {
                continue;
            }

            CableState next = state();
            std::string status;
            if (line.rfind("STATUS: ", 0) == 0) {
                status = line.substr(8);
                next = CableState::Proxying;
                const bool wants_pin =
                    status.find("Type USB key PIN") != std::string::npos ||
                    status.find("Enter USB key PIN") != std::string::npos ||
                    status.find("PIN missing") != std::string::npos ||
                    status.find("PIN rejected") != std::string::npos ||
                    status.find("type PIN again") != std::string::npos;
                if (wants_pin) {
                    set_awaiting_pin(true);
                    // A rejected PIN already names the reason. Keep that text so
                    // the PIN card can say "Wrong PIN" instead of a generic prompt.
                    if (status.find("type PIN again") == std::string::npos) {
                        status = "Type USB key PIN, Enter";
                    }
                } else if (status.find("PIN ready") != std::string::npos) {
                    set_awaiting_pin(false);
                    status = "PIN ready — hold near browser";
                } else if (status.find("Tunnel error") != std::string::npos ||
                           status.find("Tunnel closed") != std::string::npos) {
                    next = CableState::Failed;
                    set_awaiting_pin(false);
                } else if (status.find("Session complete") != std::string::npos) {
                    next = CableState::Completed;
                    set_awaiting_pin(false);
                } else if (status.find("Unlocking") != std::string::npos ||
                           status.find("Touch USB key") != std::string::npos ||
                           status.find("PIN submitted") != std::string::npos ||
                           status.find("Key confirmed") != std::string::npos) {
                    set_awaiting_pin(false);
                } else if (status.find("Key error") != std::string::npos) {
                    next = CableState::Failed;
                    set_awaiting_pin(false);
                }
            } else if (line.find("Waiting for tunnel") != std::string::npos ||
                       line.find("Registering tunnel") != std::string::npos) {
                next = CableState::Advertising;
                status = "Connecting tunnel...";
            } else if (line.find("Advertisement registered") != std::string::npos) {
                next = CableState::Advertising;
                status = "Advertising — hold near phone";
            } else if (line.find("Noise handshake complete") != std::string::npos) {
                next = CableState::TunnelConnected;
                status = "Browser connected";
            } else if (line.find("CTAP request: getAssertion") != std::string::npos ||
                       line.find("CTAP request: makeCredential") != std::string::npos) {
                next = CableState::Proxying;
                status = (line.find("makeCredential") != std::string::npos)
                             ? "Awaiting register on USB key"
                             : "Awaiting touch on USB key";
            } else if (line.find("CTAP request:") != std::string::npos) {
                next = CableState::Proxying;
                status = "Proxying to USB key";
            } else if (line.find("CTAP response:") != std::string::npos) {
                next = CableState::Proxying;
                status = "Key responded";
            } else if (line.find("Relaying CTAP") != std::string::npos) {
                next = CableState::Proxying;
                status = "USB key ready";
            } else if (line.find("Session complete") != std::string::npos) {
                next = CableState::Completed;
                status = "Session complete";
            } else if (line.find("No USB CTAP") != std::string::npos ||
                       line.find("USB device error") != std::string::npos ||
                       line.find("Fatal error") != std::string::npos ||
                       line.find("Decryption failed") != std::string::npos ||
                       line.find("Failed to register advertisement") != std::string::npos ||
                       line.find("Failed to register") != std::string::npos) {
                next = CableState::Failed;
                status = line.size() > 80 ? line.substr(0, 77) + "..." : line;
            } else if (line.find("Connection closed") != std::string::npos) {
                // Browser/iOS often closes after a stall; surface it instead of
                // letting a later "Session complete" look like success.
                if (state() != CableState::Completed) {
                    next = CableState::Failed;
                    status = "Browser disconnected";
                } else {
                    continue;
                }
            } else {
                // Ignore noisy helper chatter (CBOR dumps, debug).
                continue;
            }

            if (status.size() > 80) {
                status.resize(77);
                status += "...";
            }
            set_state(next, status);
        }
        if (start > 0) {
            log.erase(0, start);
        }
    }

    if (helper_pid_ > 0) {
        const int waited = waitpid(helper_pid_, nullptr, WNOHANG);
        if (waited == helper_pid_) {
            helper_pid_ = -1;
            if (state() != CableState::Failed && state() != CableState::Completed) {
                set_state(CableState::Completed, "caBLE helper exited");
            }
        }
    }
}

void CableSession::worker_main(QrPayload qr, HidDeviceInfo key) {
    set_state(CableState::WaitingForPhone, flow_hint_label(qr.flow));

    const bool use_live = !allow_mock_ && !key.mock;
    if (use_live) {
        // Live path: Python helper owns BLE advert + WSS + USB hidraw.
        std::string error;
        set_state(CableState::Advertising, "Starting caBLE helper...");
        if (is_st25r_path(key.path) && !St25rCtapProxy::instance().start(error)) {
            set_state(CableState::Failed, error);
            running_ = false;
            return;
        }
        if (!spawn_live_helper(qr, key, error)) {
            St25rCtapProxy::instance().stop();
            set_state(CableState::Failed, error);
            running_ = false;
            return;
        }
        set_state(CableState::Advertising, "caBLE: tunnel + BLE advert");
        while (!stop_) {
            pump_helper_output();
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        stop_helper();
        St25rCtapProxy::instance().stop();
        running_ = false;
        if (state() != CableState::Completed && state() != CableState::Failed) {
            set_state(CableState::Idle, "Stopped");
        }
        return;
    }

    // Desktop / mock path: open USB key locally and smoke-test getInfo.
    std::string error;
    {
        std::lock_guard lock(device_mutex_);
        if (!device_.open(key, error)) {
            set_state(CableState::Failed, error);
            running_ = false;
            return;
        }
    }

    set_state(CableState::TunnelConnected, "Local mock ready — proxying getInfo");
    GetInfoResult info;
    bool ok = false;
    {
        std::lock_guard lock(device_mutex_);
        if (device_.is_open()) {
            ok = authenticator_get_info(device_, info, error);
        } else {
            error = "session not active";
        }
    }
    if (ok) {
        set_state(CableState::Completed, "USB getInfo OK: " + info.summary + " (mock)");
    } else {
        set_state(CableState::Failed, "USB getInfo failed: " + error);
    }
    while (!stop_) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    {
        std::lock_guard lock(device_mutex_);
        device_.close();
    }
    running_ = false;
    if (state() != CableState::Completed && state() != CableState::Failed) {
        set_state(CableState::Idle, "Stopped");
    }
}

} // namespace fido
