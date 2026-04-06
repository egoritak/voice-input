#pragma once

#include "config.h"

class VirtualKeyboard {
public:
    VirtualKeyboard();
    ~VirtualKeyboard();

    void sendShortcut(const KeyCombo& combo);

private:
    void emit(int type, int code, int value);
    void sync();

    int fd_ = -1;
};
