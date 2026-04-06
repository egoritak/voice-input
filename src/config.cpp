#include "config.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <linux/input.h>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <unordered_map>

namespace {

std::string trim(std::string value) {
    const auto begin = value.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos) {
        return {};
    }
    const auto end = value.find_last_not_of(" \t\r\n");
    return value.substr(begin, end - begin + 1);
}

std::string uppercase(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::toupper(c));
    });
    return value;
}

std::string normalizeToken(std::string token) {
    token = trim(token);
    token = uppercase(token);
    token.erase(std::remove_if(token.begin(), token.end(), [](unsigned char c) {
        return c == '_' || c == '-' || c == ' ';
    }), token.end());
    if (token.rfind("KEY", 0) == 0) {
        token = token.substr(3);
    }
    return token;
}

const std::unordered_map<std::string, int>& keyMap() {
    static const std::unordered_map<std::string, int> key_map = {
        {"A", KEY_A}, {"B", KEY_B}, {"C", KEY_C}, {"D", KEY_D}, {"E", KEY_E}, {"F", KEY_F},
        {"G", KEY_G}, {"H", KEY_H}, {"I", KEY_I}, {"J", KEY_J}, {"K", KEY_K}, {"L", KEY_L},
        {"M", KEY_M}, {"N", KEY_N}, {"O", KEY_O}, {"P", KEY_P}, {"Q", KEY_Q}, {"R", KEY_R},
        {"S", KEY_S}, {"T", KEY_T}, {"U", KEY_U}, {"V", KEY_V}, {"W", KEY_W}, {"X", KEY_X},
        {"Y", KEY_Y}, {"Z", KEY_Z},
        {"0", KEY_0}, {"1", KEY_1}, {"2", KEY_2}, {"3", KEY_3}, {"4", KEY_4},
        {"5", KEY_5}, {"6", KEY_6}, {"7", KEY_7}, {"8", KEY_8}, {"9", KEY_9},
        {"F1", KEY_F1}, {"F2", KEY_F2}, {"F3", KEY_F3}, {"F4", KEY_F4}, {"F5", KEY_F5},
        {"F6", KEY_F6}, {"F7", KEY_F7}, {"F8", KEY_F8}, {"F9", KEY_F9}, {"F10", KEY_F10},
        {"F11", KEY_F11}, {"F12", KEY_F12},
        {"SPACE", KEY_SPACE},
        {"TAB", KEY_TAB},
        {"ENTER", KEY_ENTER},
        {"RETURN", KEY_ENTER},
        {"ESC", KEY_ESC},
        {"ESCAPE", KEY_ESC},
        {"BACKSPACE", KEY_BACKSPACE},
        {"DELETE", KEY_DELETE},
        {"INSERT", KEY_INSERT},
        {"HOME", KEY_HOME},
        {"END", KEY_END},
        {"PAGEUP", KEY_PAGEUP},
        {"PAGEDOWN", KEY_PAGEDOWN},
        {"UP", KEY_UP},
        {"DOWN", KEY_DOWN},
        {"LEFT", KEY_LEFT},
        {"RIGHT", KEY_RIGHT},
        {"LEFTBRACKET", KEY_LEFTBRACE},
        {"BRACKETLEFT", KEY_LEFTBRACE},
        {"[", KEY_LEFTBRACE},
        {"RIGHTBRACKET", KEY_RIGHTBRACE},
        {"BRACKETRIGHT", KEY_RIGHTBRACE},
        {"RIGHTBRACE", KEY_RIGHTBRACE},
        {"]", KEY_RIGHTBRACE},
        {"SEMICOLON", KEY_SEMICOLON},
        {";", KEY_SEMICOLON},
        {"APOSTROPHE", KEY_APOSTROPHE},
        {"QUOTE", KEY_APOSTROPHE},
        {"'", KEY_APOSTROPHE},
        {"COMMA", KEY_COMMA},
        {",", KEY_COMMA},
        {"DOT", KEY_DOT},
        {"PERIOD", KEY_DOT},
        {".", KEY_DOT},
        {"SLASH", KEY_SLASH},
        {"/", KEY_SLASH},
        {"BACKSLASH", KEY_BACKSLASH},
        {"\\", KEY_BACKSLASH},
        {"MINUS", KEY_MINUS},
        {"-", KEY_MINUS},
        {"EQUAL", KEY_EQUAL},
        {"=", KEY_EQUAL},
        {"GRAVE", KEY_GRAVE},
        {"BACKTICK", KEY_GRAVE},
        {"`", KEY_GRAVE},
    };
    return key_map;
}

std::string labelForKeyCode(const int key_code) {
    switch (key_code) {
        case KEY_LEFTBRACE:
            return "[";
        case KEY_RIGHTBRACE:
            return "]";
        case KEY_SEMICOLON:
            return ";";
        case KEY_APOSTROPHE:
            return "'";
        case KEY_COMMA:
            return ",";
        case KEY_DOT:
            return ".";
        case KEY_SLASH:
            return "/";
        case KEY_BACKSLASH:
            return "\\";
        case KEY_MINUS:
            return "-";
        case KEY_EQUAL:
            return "=";
        case KEY_GRAVE:
            return "`";
        default:
            break;
    }

    for (const auto& [label, code] : keyMap()) {
        if (code == key_code && label.size() <= 3) {
            return label;
        }
    }
    return "KEY_" + std::to_string(key_code);
}

bool parseBool(const std::string& value) {
    const auto normalized = normalizeToken(value);
    if (normalized == "1" || normalized == "TRUE" || normalized == "YES" || normalized == "ON") {
        return true;
    }
    if (normalized == "0" || normalized == "FALSE" || normalized == "NO" || normalized == "OFF") {
        return false;
    }
    throw std::runtime_error("Invalid boolean value: " + value);
}

std::filesystem::path expandHome(const std::string& value) {
    if (!value.empty() && value[0] == '~') {
        const char* home = std::getenv("HOME");
        if (!home) {
            throw std::runtime_error("HOME is not set, cannot expand " + value);
        }
        if (value.size() == 1) {
            return home;
        }
        if (value[1] == '/') {
            return std::filesystem::path(home) / value.substr(2);
        }
    }
    return value;
}

std::optional<Modifier> parseModifier(const std::string& token) {
    const auto normalized = normalizeToken(token);
    if (normalized == "CTRL" || normalized == "CONTROL") {
        return Modifier::Ctrl;
    }
    if (normalized == "SHIFT") {
        return Modifier::Shift;
    }
    if (normalized == "ALT" || normalized == "OPTION") {
        return Modifier::Alt;
    }
    if (normalized == "SUPER" || normalized == "WIN" || normalized == "META" || normalized == "CMD") {
        return Modifier::Super;
    }
    return std::nullopt;
}

int parseMainKey(const std::string& token) {
    const auto normalized = normalizeToken(token);
    if (const auto it = keyMap().find(normalized); it != keyMap().end()) {
        return it->second;
    }

    throw std::runtime_error("Unsupported key token: " + token);
}

KeyCombo parseKeyCombo(const std::string& raw_value) {
    KeyCombo combo;
    combo.raw_value = trim(raw_value);
    if (combo.raw_value.empty()) {
        throw std::runtime_error("Key combo must not be empty");
    }

    std::istringstream stream(combo.raw_value);
    std::string token;
    while (std::getline(stream, token, '+')) {
        token = trim(token);
        if (token.empty()) {
            continue;
        }
        if (const auto modifier = parseModifier(token)) {
            if (std::find(combo.modifiers.begin(), combo.modifiers.end(), *modifier) == combo.modifiers.end()) {
                combo.modifiers.push_back(*modifier);
            }
            continue;
        }
        if (combo.main_key != -1) {
            throw std::runtime_error("Only one non-modifier key is supported in combo: " + raw_value);
        }
        combo.main_key = parseMainKey(token);
    }

    if (combo.main_key == -1) {
        throw std::runtime_error("Key combo is missing a main key: " + raw_value);
    }
    return combo;
}

}  // namespace

AppConfig loadConfig(const std::filesystem::path& path) {
    AppConfig config;
    config.config_path = path;
    config.hotkey = parseKeyCombo("CTRL+SHIFT+]");
    config.paste_shortcut = parseKeyCombo("CTRL+V");

    std::ifstream input(path);
    if (!input) {
        throw std::runtime_error("Failed to open config file: " + path.string());
    }

    std::string line;
    int line_number = 0;
    while (std::getline(input, line)) {
        ++line_number;
        const auto comment = line.find('#');
        if (comment != std::string::npos) {
            line = line.substr(0, comment);
        }
        line = trim(line);
        if (line.empty()) {
            continue;
        }

        const auto separator = line.find('=');
        if (separator == std::string::npos) {
            throw std::runtime_error("Invalid config entry on line " + std::to_string(line_number));
        }

        const auto key = trim(line.substr(0, separator));
        const auto value = trim(line.substr(separator + 1));

        if (key == "openai_api_url") {
            config.openai_api_url = value;
        } else if (key == "openai_model") {
            config.openai_model = value;
        } else if (key == "api_key") {
            config.api_key = value;
        } else if (key == "api_key_env") {
            config.api_key_env = value;
        } else if (key == "api_key_file") {
            config.api_key_file = expandHome(value);
        } else if (key == "language") {
            config.language = value;
        } else if (key == "clipboard_backend") {
            config.clipboard_backend = value;
        } else if (key == "auto_paste") {
            config.auto_paste = parseBool(value);
        } else if (key == "sample_rate_hz") {
            config.sample_rate_hz = std::stoi(value);
        } else if (key == "channel_count") {
            config.channel_count = std::stoi(value);
        } else if (key == "frames_per_buffer") {
            config.frames_per_buffer = std::stoi(value);
        } else if (key == "temp_directory") {
            config.temp_directory = expandHome(value);
        } else if (key == "hotkey") {
            config.hotkey = parseKeyCombo(value);
        } else if (key == "paste_shortcut") {
            config.paste_shortcut = parseKeyCombo(value);
        } else {
            throw std::runtime_error("Unknown config key: " + key);
        }
    }

    if (config.sample_rate_hz <= 0 || config.channel_count <= 0 || config.frames_per_buffer <= 0) {
        throw std::runtime_error("Audio settings must be positive integers");
    }
    return config;
}

std::string describeKeyCombo(const KeyCombo& combo) {
    std::vector<std::string> parts;
    for (const Modifier modifier : combo.modifiers) {
        switch (modifier) {
            case Modifier::Ctrl:
                parts.emplace_back("Ctrl");
                break;
            case Modifier::Shift:
                parts.emplace_back("Shift");
                break;
            case Modifier::Alt:
                parts.emplace_back("Alt");
                break;
            case Modifier::Super:
                parts.emplace_back("Super");
                break;
        }
    }

    parts.emplace_back(labelForKeyCode(combo.main_key));

    std::ostringstream description;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i != 0) {
            description << '+';
        }
        description << parts[i];
    }
    return description.str();
}

bool comboUsesModifier(const KeyCombo& combo, const Modifier modifier) {
    return std::find(combo.modifiers.begin(), combo.modifiers.end(), modifier) != combo.modifiers.end();
}

int canonicalModifierKeyCode(const Modifier modifier) {
    switch (modifier) {
        case Modifier::Ctrl:
            return KEY_LEFTCTRL;
        case Modifier::Shift:
            return KEY_LEFTSHIFT;
        case Modifier::Alt:
            return KEY_LEFTALT;
        case Modifier::Super:
            return KEY_LEFTMETA;
    }
    return KEY_RESERVED;
}

bool isModifierSatisfied(const Modifier modifier, const std::vector<bool>& pressed) {
    switch (modifier) {
        case Modifier::Ctrl:
            return pressed[KEY_LEFTCTRL] || pressed[KEY_RIGHTCTRL];
        case Modifier::Shift:
            return pressed[KEY_LEFTSHIFT] || pressed[KEY_RIGHTSHIFT];
        case Modifier::Alt:
            return pressed[KEY_LEFTALT] || pressed[KEY_RIGHTALT];
        case Modifier::Super:
            return pressed[KEY_LEFTMETA] || pressed[KEY_RIGHTMETA];
    }
    return false;
}
