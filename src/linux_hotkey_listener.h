#pragma once

#include "config.h"

#include <functional>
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
    bool modifiersPressed() const;
    void handleInputEvent(const struct input_event& event, const std::function<void()>& callback);
    void openDevices();
    const std::string& pathForFd(int fd) const;
    static bool isKeyboardDevice(int fd);

    int epoll_fd_ = -1;
    std::vector<int> devices_;
    std::vector<std::string> device_paths_;
    std::vector<bool> pressed_;
    KeyCombo combo_;
};
