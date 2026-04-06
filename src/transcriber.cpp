#include "transcriber.h"

#include "process_utils.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace {

std::string trim(std::string value) {
    const auto begin = value.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos) {
        return {};
    }
    const auto end = value.find_last_not_of(" \t\r\n");
    return value.substr(begin, end - begin + 1);
}

}  // namespace

OpenAiTranscriber::OpenAiTranscriber(AppConfig config)
    : config_(std::move(config)) {
}

std::string OpenAiTranscriber::transcribe(const std::filesystem::path& audio_path) const {
    const auto curl = findExecutable("curl");
    if (!curl) {
        throw std::runtime_error("curl is required but was not found in PATH");
    }

    std::vector<std::string> args = {
        *curl,
        "--silent",
        "--show-error",
        "--fail-with-body",
        config_.openai_api_url,
        "-H",
        "Authorization: Bearer " + resolveApiKey(),
        "-F",
        "file=@" + audio_path.string() + ";type=audio/wav",
        "-F",
        "model=" + config_.openai_model,
        "-F",
        "response_format=text",
    };

    if (!config_.language.empty()) {
        args.push_back("-F");
        args.push_back("language=" + config_.language);
    }

    const ProcessResult result = runProcess(args);
    if (result.exit_code != 0) {
        throw std::runtime_error("OpenAI transcription request failed: " + trim(result.output));
    }

    const std::string transcript = trim(result.output);
    if (transcript.empty()) {
        throw std::runtime_error("OpenAI returned an empty transcript");
    }
    return transcript;
}

std::string OpenAiTranscriber::resolveApiKey() const {
    if (!config_.api_key.empty()) {
        return config_.api_key;
    }

    if (!config_.api_key_file.empty()) {
        std::ifstream input(config_.api_key_file);
        if (!input) {
            throw std::runtime_error("Failed to read api_key_file: " + config_.api_key_file.string());
        }
        std::ostringstream buffer;
        buffer << input.rdbuf();
        const auto key = trim(buffer.str());
        if (key.empty()) {
            throw std::runtime_error("api_key_file is empty: " + config_.api_key_file.string());
        }
        return key;
    }

    if (config_.api_key_env.rfind("sk-", 0) == 0) {
        return config_.api_key_env;
    }

    const char* key = std::getenv(config_.api_key_env.c_str());
    if (!key || std::string(key).empty()) {
        throw std::runtime_error("Environment variable " + config_.api_key_env + " is not set");
    }
    return key;
}
