#include "linux_hotkey_listener.h"

#include <array>
#include <cstring>
#include <filesystem>
#include <fcntl.h>
#include <linux/input.h>
#include <stdexcept>
#include <sys/epoll.h>
#include <unistd.h>

namespace {

constexpr std::size_t kBitsPerLong = sizeof(unsigned long) * 8;

bool testBit(const unsigned long* bits, const int bit) {
    return (bits[bit / static_cast<int>(kBitsPerLong)] >> (bit % static_cast<int>(kBitsPerLong))) & 1UL;
}

}  // namespace

LinuxHotkeyListener::LinuxHotkeyListener(KeyCombo combo)
    : pressed_(KEY_MAX + 1, false),
      combo_(std::move(combo)) {
    epoll_fd_ = epoll_create1(EPOLL_CLOEXEC);
    if (epoll_fd_ < 0) {
        throw std::runtime_error("epoll_create1 failed: " + std::string(std::strerror(errno)));
    }
    openDevices();
    if (devices_.empty()) {
        throw std::runtime_error("No readable keyboard event devices were found under /dev/input");
    }
}

LinuxHotkeyListener::~LinuxHotkeyListener() {
    for (const int fd : devices_) {
        if (fd >= 0) {
            close(fd);
        }
    }
    if (epoll_fd_ >= 0) {
        close(epoll_fd_);
    }
}

void LinuxHotkeyListener::pollOnce(const int timeout_ms, const std::function<void()>& callback) {
    std::array<epoll_event, 16> events{};
    const int count = epoll_wait(epoll_fd_, events.data(), static_cast<int>(events.size()), timeout_ms);
    if (count < 0) {
        if (errno == EINTR) {
            return;
        }
        throw std::runtime_error("epoll_wait failed: " + std::string(std::strerror(errno)));
    }

    for (int i = 0; i < count; ++i) {
        const int fd = events[i].data.fd;
        while (true) {
            input_event event{};
            const ssize_t bytes = read(fd, &event, sizeof(event));
            if (bytes < 0) {
                if (errno == EAGAIN || errno == EWOULDBLOCK) {
                    break;
                }
                throw std::runtime_error("read failed for " + pathForFd(fd) + ": " + std::string(std::strerror(errno)));
            }
            if (bytes == 0) {
                break;
            }
            if (bytes == sizeof(event)) {
                handleInputEvent(event, callback);
            }
        }
    }
}

std::vector<std::string> LinuxHotkeyListener::devicePaths() const {
    return device_paths_;
}

bool LinuxHotkeyListener::modifiersPressed() const {
    for (const Modifier modifier : combo_.modifiers) {
        if (!isModifierSatisfied(modifier, pressed_)) {
            return false;
        }
    }
    return true;
}

void LinuxHotkeyListener::handleInputEvent(const input_event& event, const std::function<void()>& callback) {
    if (event.type != EV_KEY || event.code > KEY_MAX) {
        return;
    }

    if (event.value == 0) {
        pressed_[event.code] = false;
        return;
    }

    if (event.value != 1) {
        return;
    }

    pressed_[event.code] = true;
    if (event.code == combo_.main_key && modifiersPressed()) {
        callback();
    }
}

void LinuxHotkeyListener::openDevices() {
    for (const auto& entry : std::filesystem::directory_iterator("/dev/input")) {
        if (!entry.is_character_file()) {
            continue;
        }
        const auto filename = entry.path().filename().string();
        if (filename.rfind("event", 0) != 0) {
            continue;
        }

        const int fd = open(entry.path().c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) {
            continue;
        }
        if (!isKeyboardDevice(fd)) {
            close(fd);
            continue;
        }

        epoll_event event{};
        event.events = EPOLLIN;
        event.data.fd = fd;
        if (epoll_ctl(epoll_fd_, EPOLL_CTL_ADD, fd, &event) != 0) {
            close(fd);
            continue;
        }
        devices_.push_back(fd);
        device_paths_.push_back(entry.path().string());
    }
}

const std::string& LinuxHotkeyListener::pathForFd(const int fd) const {
    for (std::size_t i = 0; i < devices_.size(); ++i) {
        if (devices_[i] == fd) {
            return device_paths_[i];
        }
    }
    static const std::string unknown = "<unknown>";
    return unknown;
}

bool LinuxHotkeyListener::isKeyboardDevice(const int fd) {
    std::array<unsigned long, (EV_MAX / kBitsPerLong) + 2> ev_bits{};
    if (ioctl(fd, EVIOCGBIT(0, sizeof(ev_bits)), ev_bits.data()) < 0) {
        return false;
    }
    if (!testBit(ev_bits.data(), EV_KEY)) {
        return false;
    }

    std::array<unsigned long, (KEY_MAX / kBitsPerLong) + 2> key_bits{};
    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(key_bits)), key_bits.data()) < 0) {
        return false;
    }

    const bool has_letters = testBit(key_bits.data(), KEY_A) && testBit(key_bits.data(), KEY_Z);
    const bool has_space = testBit(key_bits.data(), KEY_SPACE);
    const bool has_ctrl = testBit(key_bits.data(), KEY_LEFTCTRL) || testBit(key_bits.data(), KEY_RIGHTCTRL);
    return has_letters && has_space && has_ctrl;
}
