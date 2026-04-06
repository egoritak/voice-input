#pragma once

#include <filesystem>
#include <string>
#include <vector>

enum class Modifier {
    Ctrl,
    Shift,
    Alt,
    Super,
};

struct KeyCombo {
    std::vector<Modifier> modifiers;
    int main_key = -1;
    std::string raw_value;
};

struct AppConfig {
    std::filesystem::path config_path;
    std::string openai_api_url = "https://api.openai.com/v1/audio/transcriptions";
    std::string openai_model = "gpt-4o-mini-transcribe";
    std::string api_key;
    std::string api_key_env = "OPENAI_API_KEY";
    std::filesystem::path api_key_file;
    std::string language;
    std::string clipboard_backend = "auto";
    bool auto_paste = true;
    int sample_rate_hz = 16000;
    int channel_count = 1;
    int frames_per_buffer = 256;
    std::filesystem::path temp_directory = std::filesystem::temp_directory_path();
    KeyCombo hotkey;
    KeyCombo paste_shortcut;
};

AppConfig loadConfig(const std::filesystem::path& path);
std::string describeKeyCombo(const KeyCombo& combo);
bool comboUsesModifier(const KeyCombo& combo, Modifier modifier);
int canonicalModifierKeyCode(Modifier modifier);
bool isModifierSatisfied(Modifier modifier, const std::vector<bool>& pressed);
