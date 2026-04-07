#include "linux_hotkey_listener.h"

#include <X11/XKBlib.h>
#include <X11/keysym.h>
#include <array>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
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
        openX11Fallback();
    }
    if (devices_.empty() && !x11_display_) {
        throw std::runtime_error("No readable keyboard event devices were found under /dev/input, and X11 hotkey fallback is unavailable");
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
    closeX11Fallback();
}

void LinuxHotkeyListener::pollOnce(const int timeout_ms, const std::function<void()>& callback) {
    if (x11_display_) {
        pollX11Once(timeout_ms, callback);
        return;
    }
    pollEvdevOnce(timeout_ms, callback);
}

void LinuxHotkeyListener::pollEvdevOnce(const int timeout_ms, const std::function<void()>& callback) {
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

void LinuxHotkeyListener::pollX11Once(const int timeout_ms, const std::function<void()>& callback) {
    if (!x11_display_) {
        return;
    }

    if (XPending(x11_display_) == 0) {
        pollfd x11_fd{};
        x11_fd.fd = ConnectionNumber(x11_display_);
        x11_fd.events = POLLIN;
        const int ready = poll(&x11_fd, 1, timeout_ms);
        if (ready < 0) {
            if (errno == EINTR) {
                return;
            }
            throw std::runtime_error("poll failed for X11 hotkey listener: " + std::string(std::strerror(errno)));
        }
        if (ready == 0) {
            return;
        }
    }

    while (XPending(x11_display_) > 0) {
        XEvent event{};
        XNextEvent(x11_display_, &event);
        if ((event.type == KeyPress || event.type == KeyRelease) && event.xkey.keycode == static_cast<unsigned int>(x11_keycode_)) {
            if (!isIgnoredX11ModifierMask(event.xkey.state)) {
                continue;
            }

            if (event.type == KeyPress) {
                if (!x11_hotkey_pressed_) {
                    x11_hotkey_pressed_ = true;
                    callback();
                }
            } else {
                x11_hotkey_pressed_ = false;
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
    std::error_code directory_error;
    const std::filesystem::directory_iterator begin("/dev/input", directory_error);
    if (directory_error) {
        return;
    }

    for (const auto& entry : begin) {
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

void LinuxHotkeyListener::openX11Fallback() {
    if (devices_.size() > 0 || x11_display_) {
        return;
    }

    if (!std::getenv("DISPLAY")) {
        return;
    }

    x11_display_ = XOpenDisplay(nullptr);
    if (!x11_display_) {
        return;
    }

    Bool detectable_auto_repeat_supported = False;
    XkbSetDetectableAutoRepeat(x11_display_, True, &detectable_auto_repeat_supported);

    const KeySym keysym = keysymForKeyCode(combo_.main_key);
    if (keysym == NoSymbol) {
        closeX11Fallback();
        throw std::runtime_error("X11 hotkey fallback does not support key code " + std::to_string(combo_.main_key));
    }

    x11_keycode_ = XKeysymToKeycode(x11_display_, keysym);
    if (x11_keycode_ == 0) {
        closeX11Fallback();
        throw std::runtime_error("Failed to map hotkey to an X11 keycode");
    }

    x11_root_ = DefaultRootWindow(x11_display_);
    x11_ignored_modifier_masks_ = {0U, LockMask, Mod2Mask, static_cast<unsigned int>(LockMask | Mod2Mask)};
    const unsigned int modifiers = x11ModifierMask();
    for (const unsigned int ignored_mask : x11_ignored_modifier_masks_) {
        XGrabKey(x11_display_, x11_keycode_, static_cast<int>(modifiers | ignored_mask), x11_root_, True, GrabModeAsync, GrabModeAsync);
    }
    XSync(x11_display_, False);
}

void LinuxHotkeyListener::closeX11Fallback() {
    if (!x11_display_) {
        return;
    }

    if (x11_keycode_ != 0) {
        const unsigned int modifiers = x11ModifierMask();
        for (const unsigned int ignored_mask : x11_ignored_modifier_masks_) {
            XUngrabKey(x11_display_, x11_keycode_, static_cast<int>(modifiers | ignored_mask), x11_root_);
        }
        XSync(x11_display_, False);
    }

    XCloseDisplay(x11_display_);
    x11_display_ = nullptr;
    x11_root_ = 0;
    x11_keycode_ = 0;
    x11_hotkey_pressed_ = false;
    x11_ignored_modifier_masks_.clear();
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

KeySym LinuxHotkeyListener::keysymForKeyCode(const int key_code) {
    switch (key_code) {
        case KEY_A: return XK_a;
        case KEY_B: return XK_b;
        case KEY_C: return XK_c;
        case KEY_D: return XK_d;
        case KEY_E: return XK_e;
        case KEY_F: return XK_f;
        case KEY_G: return XK_g;
        case KEY_H: return XK_h;
        case KEY_I: return XK_i;
        case KEY_J: return XK_j;
        case KEY_K: return XK_k;
        case KEY_L: return XK_l;
        case KEY_M: return XK_m;
        case KEY_N: return XK_n;
        case KEY_O: return XK_o;
        case KEY_P: return XK_p;
        case KEY_Q: return XK_q;
        case KEY_R: return XK_r;
        case KEY_S: return XK_s;
        case KEY_T: return XK_t;
        case KEY_U: return XK_u;
        case KEY_V: return XK_v;
        case KEY_W: return XK_w;
        case KEY_X: return XK_x;
        case KEY_Y: return XK_y;
        case KEY_Z: return XK_z;
        case KEY_0: return XK_0;
        case KEY_1: return XK_1;
        case KEY_2: return XK_2;
        case KEY_3: return XK_3;
        case KEY_4: return XK_4;
        case KEY_5: return XK_5;
        case KEY_6: return XK_6;
        case KEY_7: return XK_7;
        case KEY_8: return XK_8;
        case KEY_9: return XK_9;
        case KEY_F1: return XK_F1;
        case KEY_F2: return XK_F2;
        case KEY_F3: return XK_F3;
        case KEY_F4: return XK_F4;
        case KEY_F5: return XK_F5;
        case KEY_F6: return XK_F6;
        case KEY_F7: return XK_F7;
        case KEY_F8: return XK_F8;
        case KEY_F9: return XK_F9;
        case KEY_F10: return XK_F10;
        case KEY_F11: return XK_F11;
        case KEY_F12: return XK_F12;
        case KEY_SPACE: return XK_space;
        case KEY_TAB: return XK_Tab;
        case KEY_ENTER: return XK_Return;
        case KEY_ESC: return XK_Escape;
        case KEY_BACKSPACE: return XK_BackSpace;
        case KEY_DELETE: return XK_Delete;
        case KEY_INSERT: return XK_Insert;
        case KEY_HOME: return XK_Home;
        case KEY_END: return XK_End;
        case KEY_PAGEUP: return XK_Page_Up;
        case KEY_PAGEDOWN: return XK_Page_Down;
        case KEY_UP: return XK_Up;
        case KEY_DOWN: return XK_Down;
        case KEY_LEFT: return XK_Left;
        case KEY_RIGHT: return XK_Right;
        case KEY_LEFTBRACE: return XK_bracketleft;
        case KEY_RIGHTBRACE: return XK_bracketright;
        case KEY_SEMICOLON: return XK_semicolon;
        case KEY_APOSTROPHE: return XK_apostrophe;
        case KEY_COMMA: return XK_comma;
        case KEY_DOT: return XK_period;
        case KEY_SLASH: return XK_slash;
        case KEY_BACKSLASH: return XK_backslash;
        case KEY_MINUS: return XK_minus;
        case KEY_EQUAL: return XK_equal;
        case KEY_GRAVE: return XK_grave;
        default:
            return NoSymbol;
    }
}

unsigned int LinuxHotkeyListener::x11ModifierMask() const {
    unsigned int mask = 0;
    for (const Modifier modifier : combo_.modifiers) {
        switch (modifier) {
            case Modifier::Ctrl:
                mask |= ControlMask;
                break;
            case Modifier::Shift:
                mask |= ShiftMask;
                break;
            case Modifier::Alt:
                mask |= Mod1Mask;
                break;
            case Modifier::Super:
                mask |= Mod4Mask;
                break;
        }
    }
    return mask;
}

bool LinuxHotkeyListener::isIgnoredX11ModifierMask(const unsigned int state) const {
    const unsigned int relevant_state = state & static_cast<unsigned int>(ShiftMask | ControlMask | Mod1Mask | Mod2Mask | Mod4Mask | LockMask);
    const unsigned int required_modifiers = x11ModifierMask();
    for (const unsigned int ignored_mask : x11_ignored_modifier_masks_) {
        if (relevant_state == static_cast<unsigned int>(required_modifiers | ignored_mask)) {
            return true;
        }
    }
    return false;
}
