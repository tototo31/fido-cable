#include "key_manage.h"

#include "ctap_hid.h"
#include "ctap_pcsc.h"
#include "ctap_st25r.h"
#include "st25r_proxy.h"

#include <cctype>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

namespace fido {
namespace {

namespace fs = std::filesystem;

bool is_hidraw_path(const std::string& path) {
    constexpr const char* kPrefix = "/dev/hidraw";
    constexpr size_t kPrefixLen = 11;
    if (path.size() <= kPrefixLen || path.compare(0, kPrefixLen, kPrefix) != 0) {
        return false;
    }
    for (size_t i = kPrefixLen; i < path.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(path[i]))) {
            return false;
        }
    }
    return true;
}

std::string find_key_manage_script() {
    const char* candidates[] = {
        "/usr/share/fido-cable/cable-auth/key_manage.py",
        "/usr/local/share/fido-cable/cable-auth/key_manage.py",
    };
    for (const char* path : candidates) {
        if (fs::exists(path)) {
            return path;
        }
    }
    if (const char* home = std::getenv("HOME"); home && home[0] != '\0') {
        const fs::path local = fs::path(home) / ".local/share/fido-cable/cable-auth/key_manage.py";
        if (fs::exists(local)) {
            return local.string();
        }
    }
    if (fs::exists("tools/cable-auth/key_manage.py")) {
        return fs::absolute("tools/cable-auth/key_manage.py").string();
    }
    return {};
}

void secure_clear(std::string& value) {
    if (!value.empty()) {
        explicit_bzero(value.data(), value.size());
        value.clear();
        value.shrink_to_fit();
    }
}

bool parse_helper_line(const std::string& line, int* retries, std::string& error) {
    if (line.rfind("OK", 0) == 0) {
        if (retries && line.size() > 3) {
            *retries = std::atoi(line.c_str() + 3);
        }
        return true;
    }
    if (line.rfind("ERR 0x", 0) == 0 && line.size() >= 8) {
        const int code = static_cast<int>(std::strtoul(line.c_str() + 6, nullptr, 16));
        if (code >= 0 && code <= 255) {
            error = ctap_status_text(static_cast<uint8_t>(code));
            return false;
        }
    }
    if (line.rfind("ERR ", 0) == 0) {
        error = line.substr(4);
        if (error.empty()) {
            error = "PIN change failed";
        }
        return false;
    }
    error = "PIN helper failed";
    return false;
}

bool run_helper(const std::string& key_path,
                const char* action,
                std::string stdin_body,
                int* retries,
                std::string& error) {
    const bool pcsc = is_pcsc_path(key_path);
    const bool st25r = is_st25r_path(key_path);
    if (!pcsc && !st25r && !is_hidraw_path(key_path)) {
        secure_clear(stdin_body);
        error = "USB key required";
        return false;
    }
    const std::string reader = pcsc ? pcsc_reader_from_path(key_path) : std::string();
    if (pcsc && reader.empty()) {
        secure_clear(stdin_body);
        error = "PC/SC reader missing";
        return false;
    }
    if (st25r && !St25rCtapProxy::instance().start(error)) {
        secure_clear(stdin_body);
        return false;
    }
    const std::string script = find_key_manage_script();
    if (script.empty()) {
        if (st25r) {
            St25rCtapProxy::instance().stop();
        }
        secure_clear(stdin_body);
        error = "PIN helper missing";
        return false;
    }

    int in_pipe[2] = {-1, -1};
    int out_pipe[2] = {-1, -1};
    if (pipe(in_pipe) != 0 || pipe(out_pipe) != 0) {
        if (st25r) {
            St25rCtapProxy::instance().stop();
        }
        secure_clear(stdin_body);
        error = "PIN pipe failed";
        return false;
    }

    const pid_t pid = fork();
    if (pid < 0) {
        if (st25r) {
            St25rCtapProxy::instance().stop();
        }
        secure_clear(stdin_body);
        ::close(in_pipe[0]);
        ::close(in_pipe[1]);
        ::close(out_pipe[0]);
        ::close(out_pipe[1]);
        error = "Could not start PIN helper";
        return false;
    }

    if (pid == 0) {
        dup2(in_pipe[0], STDIN_FILENO);
        dup2(out_pipe[1], STDOUT_FILENO);
        const int devnull = ::open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            dup2(devnull, STDERR_FILENO);
            if (devnull > 2) {
                ::close(devnull);
            }
        }
        ::close(in_pipe[0]);
        ::close(in_pipe[1]);
        ::close(out_pipe[0]);
        ::close(out_pipe[1]);

        const std::string path_env = st25r ? ("FIDO_ST25R_SOCK=" + St25rCtapProxy::instance().socket_path())
                                           : (pcsc ? ("FIDO_PCSC_READER=" + reader) : ("FIDO_USB_PATH=" + key_path));
        const std::string script_copy = script;
        char python[] = "/usr/bin/python3";
        char* argv[] = {python, const_cast<char*>(script_copy.c_str()), const_cast<char*>(action), nullptr};
        char env_path[] = "PATH=/usr/bin:/bin";
        char env_unbuf[] = "PYTHONUNBUFFERED=1";
        char* envp[] = {env_path, env_unbuf, const_cast<char*>(path_env.c_str()), nullptr};
        execve(python, argv, envp);
        _exit(127);
    }

    ::close(in_pipe[0]);
    ::close(out_pipe[1]);
    const char* data = stdin_body.data();
    size_t remaining = stdin_body.size();
    while (remaining > 0) {
        const ssize_t n = ::write(in_pipe[1], data, remaining);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }
        data += n;
        remaining -= static_cast<size_t>(n);
    }
    secure_clear(stdin_body);
    ::close(in_pipe[1]);
    const int out_flags = fcntl(out_pipe[0], F_GETFL, 0);
    if (out_flags >= 0) {
        fcntl(out_pipe[0], F_SETFL, out_flags | O_NONBLOCK);
    }

    std::string output;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
    int status = 0;
    bool exited = false;
    while (std::chrono::steady_clock::now() < deadline) {
        char buf[256];
        const ssize_t n = ::read(out_pipe[0], buf, sizeof(buf));
        if (n > 0) {
            output.append(buf, static_cast<size_t>(n));
        } else if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
            break;
        }
        const pid_t waited = waitpid(pid, &status, WNOHANG);
        if (waited == pid) {
            exited = true;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    if (!exited) {
        kill(pid, SIGKILL);
        waitpid(pid, &status, 0);
        ::close(out_pipe[0]);
        if (st25r) {
            St25rCtapProxy::instance().stop();
        }
        error = "Key timed out";
        return false;
    }
    char buf[256];
    while (true) {
        const ssize_t n = ::read(out_pipe[0], buf, sizeof(buf));
        if (n <= 0) {
            break;
        }
        output.append(buf, static_cast<size_t>(n));
    }
    ::close(out_pipe[0]);

    const auto nl = output.find('\n');
    const std::string line = output.substr(0, nl == std::string::npos ? output.size() : nl);
    if (st25r) {
        St25rCtapProxy::instance().stop();
    }
    if (line.empty()) {
        error = "PIN helper failed";
        return false;
    }
    return parse_helper_line(line, retries, error);
}

} // namespace

bool key_pin_retries(const std::string& hidraw_path, int& retries, std::string& error) {
    retries = -1;
    return run_helper(hidraw_path, "retries", {}, &retries, error);
}

bool key_set_pin(const std::string& hidraw_path, const std::string& pin, std::string& error) {
    std::string body = pin;
    body.push_back('\n');
    return run_helper(hidraw_path, "set", std::move(body), nullptr, error);
}

bool key_change_pin(const std::string& hidraw_path,
                    const std::string& current_pin,
                    const std::string& new_pin,
                    std::string& error) {
    std::string body = current_pin;
    body.push_back('\n');
    body += new_pin;
    body.push_back('\n');
    return run_helper(hidraw_path, "change", std::move(body), nullptr, error);
}

} // namespace fido
