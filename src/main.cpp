#include "audio_recorder.h"
#include "clipboard_manager.h"
#include "config.h"
#include "linux_hotkey_listener.h"
#include "recording_visualizer.h"
#include "text_injector.h"
#include "transcriber.h"

#include <atomic>
#include <chrono>
#include <csignal>
#include <filesystem>
#include <iostream>
#include <memory>
#include <mutex>
#include <thread>

namespace {

std::atomic<bool> g_should_exit = false;

void handleSignal(int) {
    g_should_exit = true;
}

class VoiceInputApp {
public:
    explicit VoiceInputApp(AppConfig config)
        : config_(std::move(config)),
          recorder_(
              config_.sample_rate_hz,
              config_.channel_count,
              config_.frames_per_buffer,
              [this](float level) {
                  visualizer_.submitLevel(level);
              }),
          transcriber_(config_),
          clipboard_(config_.clipboard_backend) {
    }

    ~VoiceInputApp() {
        if (recorder_.isRecording()) {
            recorder_.stop();
        }
        if (worker_.joinable()) {
            worker_.join();
        }
    }

    void onHotkey() {
        std::lock_guard lock(state_mutex_);

        if (state_ == State::Transcribing) {
            std::cout << "Hotkey ignored while transcription is already running." << std::endl;
            return;
        }

        if (state_ == State::Idle) {
            if (worker_.joinable()) {
                worker_.join();
            }
            visualizer_.start();
            try {
                recorder_.start();
                state_ = State::Recording;
                std::cout << "Recording started." << std::endl;
                return;
            } catch (...) {
                visualizer_.stop();
                throw;
            }
        }

        const auto samples = recorder_.stop();
        visualizer_.stop();
        state_ = State::Transcribing;
        std::cout << "Recording stopped. Uploading audio to OpenAI..." << std::endl;
        worker_ = std::thread(&VoiceInputApp::transcribeAndPaste, this, std::move(samples));
    }

    void reapBackgroundProcesses() {
        clipboard_.reap();
    }

private:
    enum class State {
        Idle,
        Recording,
        Transcribing,
    };

    void transcribeAndPaste(std::vector<int16_t> samples) {
        std::filesystem::path audio_path;
        try {
            if (samples.empty()) {
                throw std::runtime_error("No audio was recorded");
            }

            audio_path = writeWaveFile(config_.temp_directory, samples, config_.sample_rate_hz, config_.channel_count);
            const std::string transcript = transcriber_.transcribe(audio_path);
            clipboard_.setText(transcript);

            std::cout << "Transcript copied to clipboard: " << transcript << std::endl;
            if (config_.auto_paste) {
                tryAutoPaste();
            }
        } catch (const std::exception& error) {
            std::cerr << "Transcription failed: " << error.what() << std::endl;
        }

        if (!audio_path.empty()) {
            std::error_code remove_error;
            std::filesystem::remove(audio_path, remove_error);
        }

        std::lock_guard lock(state_mutex_);
        state_ = State::Idle;
    }

    void tryAutoPaste() {
        if (auto_paste_disabled_) {
            return;
        }

        try {
            if (!keyboard_) {
                keyboard_ = std::make_unique<VirtualKeyboard>();
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(120));
            keyboard_->sendShortcut(config_.paste_shortcut);
            std::cout << "Paste shortcut sent." << std::endl;
        } catch (const std::exception& error) {
            auto_paste_disabled_ = true;
            std::cerr << "Auto-paste disabled: " << error.what()
                      << ". Transcript remains in the clipboard." << std::endl;
        }
    }

    AppConfig config_;
    RecordingVisualizer visualizer_;
    AudioRecorder recorder_;
    OpenAiTranscriber transcriber_;
    ClipboardManager clipboard_;
    std::unique_ptr<VirtualKeyboard> keyboard_;
    bool auto_paste_disabled_ = false;
    std::mutex state_mutex_;
    State state_ = State::Idle;
    std::thread worker_;
};

std::filesystem::path defaultConfigPath() {
    return std::filesystem::current_path() / "config" / "voice_input.conf";
}

}  // namespace

int main(int argc, char** argv) {
    std::signal(SIGINT, handleSignal);
    std::signal(SIGTERM, handleSignal);

    try {
        std::filesystem::path config_path = defaultConfigPath();
        for (int i = 1; i < argc; ++i) {
            const std::string_view arg(argv[i]);
            if (arg == "--config") {
                if (i + 1 >= argc) {
                    throw std::runtime_error("--config requires a path");
                }
                config_path = argv[++i];
                continue;
            }
            throw std::runtime_error("Unknown argument: " + std::string(arg));
        }

        AppConfig config = loadConfig(config_path);
        VoiceInputApp app(config);
        LinuxHotkeyListener listener(config.hotkey);

        std::cout << "voice-input-daemon is running." << std::endl;
        std::cout << "Config: " << config.config_path << std::endl;
        std::cout << "Hotkey: " << describeKeyCombo(config.hotkey) << std::endl;
        std::cout << "Paste shortcut: " << describeKeyCombo(config.paste_shortcut) << std::endl;

        while (!g_should_exit) {
            listener.pollOnce(250, [&app]() {
                app.onHotkey();
            });
            app.reapBackgroundProcesses();
        }
    } catch (const std::exception& error) {
        std::cerr << "Fatal error: " << error.what() << std::endl;
        return 1;
    }

    return 0;
}
