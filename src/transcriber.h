#pragma once

#include "config.h"

#include <filesystem>
#include <string>

class OpenAiTranscriber {
public:
    explicit OpenAiTranscriber(AppConfig config);

    std::string transcribe(const std::filesystem::path& audio_path) const;

private:
    std::string resolveApiKey() const;

    AppConfig config_;
};
