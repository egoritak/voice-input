#include "clipboard_manager.h"

#include "process_utils.h"

#include <algorithm>
#include <cctype>
#include <csignal>
#include <stdexcept>
#include <string>
#include <sys/wait.h>

namespace {

std::string normalize(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

}  // namespace

ClipboardManager::ClipboardManager(std::string backend)
    : configured_backend_(Backend::Auto) {
    backend = normalize(std::move(backend));
    if (backend == "auto") {
        configured_backend_ = Backend::Auto;
    } else if (backend == "xclip") {
        configured_backend_ = Backend::Xclip;
    } else if (backend == "wl-copy" || backend == "wlcopy") {
        configured_backend_ = Backend::WlCopy;
    } else {
        throw std::runtime_error("Unsupported clipboard_backend: " + backend);
    }
}

ClipboardManager::~ClipboardManager() {
    reapExistingChild(true);
}

void ClipboardManager::setText(const std::string& text) {
    reapExistingChild(true);

    const Backend backend = resolveBackend();
    std::vector<std::string> args;
    switch (backend) {
        case Backend::Xclip:
            if (!std::getenv("DISPLAY")) {
                throw std::runtime_error("xclip requires DISPLAY to be set");
            }
            args = {"xclip", "-selection", "clipboard", "-in", "-quiet"};
            break;
        case Backend::WlCopy:
            if (!std::getenv("WAYLAND_DISPLAY")) {
                throw std::runtime_error("wl-copy requires WAYLAND_DISPLAY to be set");
            }
            args = {"wl-copy", "--type", "text/plain;charset=utf-8"};
            break;
        case Backend::Auto:
            break;
    }

    clipboard_child_pid_ = spawnProcessWithInput(args, text);
}

void ClipboardManager::reap() {
    reapExistingChild(false);
}

ClipboardManager::Backend ClipboardManager::resolveBackend() const {
    if (configured_backend_ == Backend::Xclip || configured_backend_ == Backend::WlCopy) {
        const char* executable = configured_backend_ == Backend::Xclip ? "xclip" : "wl-copy";
        if (!findExecutable(executable)) {
            throw std::runtime_error(std::string(executable) + " is not installed or not in PATH");
        }
        return configured_backend_;
    }

    if (std::getenv("WAYLAND_DISPLAY") && findExecutable("wl-copy")) {
        return Backend::WlCopy;
    }
    if (std::getenv("DISPLAY") && findExecutable("xclip")) {
        return Backend::Xclip;
    }
    if (findExecutable("wl-copy")) {
        return Backend::WlCopy;
    }
    if (findExecutable("xclip")) {
        return Backend::Xclip;
    }
    throw std::runtime_error("No clipboard helper found. Install wl-clipboard or xclip.");
}

void ClipboardManager::reapExistingChild(const bool terminate_running) {
    if (clipboard_child_pid_ <= 0) {
        return;
    }

    int status = 0;
    const pid_t result = waitpid(clipboard_child_pid_, &status, WNOHANG);
    if (result == 0 && terminate_running) {
        terminateProcess(clipboard_child_pid_);
    } else if (result == clipboard_child_pid_) {
        clipboard_child_pid_ = -1;
        return;
    }

    if (result == 0 || result == clipboard_child_pid_) {
        clipboard_child_pid_ = -1;
    }
}
