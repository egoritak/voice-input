#pragma once

#include <sys/types.h>

#include <string>

class ClipboardManager {
public:
    explicit ClipboardManager(std::string backend);
    ~ClipboardManager();

    void setText(const std::string& text);
    void reap();

private:
    enum class Backend {
        Auto,
        Xclip,
        WlCopy,
    };

    Backend resolveBackend() const;
    void reapExistingChild(bool terminate_running);

    Backend configured_backend_;
    pid_t clipboard_child_pid_ = -1;
};
