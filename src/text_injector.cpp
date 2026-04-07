#include "text_injector.h"

#include "config.h"

#include <cerrno>
#include <chrono>
#include <cstring>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <stdexcept>
#include <thread>
#include <unistd.h>

namespace {

std::runtime_error makeErrnoError(const std::string& label) {
    const int saved_errno = errno;
    return std::runtime_error(label + ": " + std::strerror(saved_errno));
}

void checkIoctl(const int result, const char* label) {
    if (result < 0) {
        throw makeErrnoError(std::string(label) + " failed");
    }
}

}  // namespace

VirtualKeyboard::VirtualKeyboard() {
    fd_ = open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd_ < 0) {
        throw makeErrnoError("Failed to open /dev/uinput");
    }

    checkIoctl(ioctl(fd_, UI_SET_EVBIT, EV_KEY), "UI_SET_EVBIT(EV_KEY)");
    checkIoctl(ioctl(fd_, UI_SET_EVBIT, EV_SYN), "UI_SET_EVBIT(EV_SYN)");

    for (int code = 0; code <= KEY_MAX; ++code) {
        checkIoctl(ioctl(fd_, UI_SET_KEYBIT, code), "UI_SET_KEYBIT");
    }

    uinput_setup setup{};
    setup.id.bustype = BUS_USB;
    setup.id.vendor = 0x1;
    setup.id.product = 0x1;
    std::strncpy(setup.name, "voice-input-virtual-keyboard", UINPUT_MAX_NAME_SIZE - 1);

    checkIoctl(ioctl(fd_, UI_DEV_SETUP, &setup), "UI_DEV_SETUP");
    checkIoctl(ioctl(fd_, UI_DEV_CREATE), "UI_DEV_CREATE");
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
}

VirtualKeyboard::~VirtualKeyboard() {
    if (fd_ >= 0) {
        ioctl(fd_, UI_DEV_DESTROY);
        close(fd_);
    }
}

void VirtualKeyboard::sendShortcut(const KeyCombo& combo) {
    for (const Modifier modifier : combo.modifiers) {
        emit(EV_KEY, canonicalModifierKeyCode(modifier), 1);
        sync();
        std::this_thread::sleep_for(std::chrono::milliseconds(8));
    }

    emit(EV_KEY, combo.main_key, 1);
    sync();
    std::this_thread::sleep_for(std::chrono::milliseconds(8));
    emit(EV_KEY, combo.main_key, 0);
    sync();
    std::this_thread::sleep_for(std::chrono::milliseconds(8));

    for (auto it = combo.modifiers.rbegin(); it != combo.modifiers.rend(); ++it) {
        emit(EV_KEY, canonicalModifierKeyCode(*it), 0);
        sync();
        std::this_thread::sleep_for(std::chrono::milliseconds(8));
    }
}

void VirtualKeyboard::emit(const int type, const int code, const int value) {
    input_event event{};
    event.type = static_cast<__u16>(type);
    event.code = static_cast<__u16>(code);
    event.value = value;
    if (write(fd_, &event, sizeof(event)) != sizeof(event)) {
        throw makeErrnoError("Failed to emit uinput event");
    }
}

void VirtualKeyboard::sync() {
    emit(EV_SYN, SYN_REPORT, 0);
}
