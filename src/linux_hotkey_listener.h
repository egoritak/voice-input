#pragma once

#include "config.h"

#include <functional>
#include <X11/Xlib.h>
#include <linux/input.h>
#include <string>
#include <vector>

class LinuxHotkeyListener {
public:
    explicit LinuxHotkeyListener(KeyCombo combo);
    ~LinuxHotkeyListener();

    void pollOnce(int timeout_ms, const std::function<void()>& callback);
    std::vector<std::string> devicePaths() const;

private:
    void pollEvdevOnce(int timeout_ms, const std::function<void()>& callback);
    void pollX11Once(int timeout_ms, const std::function<void()>& callback);
    bool modifiersPressed() const;
    void handleInputEvent(const struct input_event& event, const std::function<void()>& callback);
    void openDevices();
    void openX11Fallback();
    void closeX11Fallback();
    const std::string& pathForFd(int fd) const;
    static bool isKeyboardDevice(int fd);
    static KeySym keysymForKeyCode(int key_code);
    unsigned int x11ModifierMask() const;
    bool isIgnoredX11ModifierMask(unsigned int mask) const;

    int epoll_fd_ = -1;
    std::vector<int> devices_;
    std::vector<std::string> device_paths_;
    std::vector<bool> pressed_;
    KeyCombo combo_;
    Display* x11_display_ = nullptr;
    Window x11_root_ = 0;
    int x11_keycode_ = 0;
    bool x11_hotkey_pressed_ = false;
    std::vector<unsigned int> x11_ignored_modifier_masks_;
};
