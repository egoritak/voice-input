#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <portaudio.h>
#include <vector>

class AudioRecorder {
public:
    AudioRecorder(int sample_rate_hz, int channel_count, int frames_per_buffer);
    ~AudioRecorder();

    void start();
    std::vector<int16_t> stop();
    bool isRecording() const noexcept;

private:
    static int recordCallback(
        const void* input_buffer,
        void* output_buffer,
        unsigned long frames_per_buffer,
        const PaStreamCallbackTimeInfo* time_info,
        PaStreamCallbackFlags status_flags,
        void* user_data);
    void closeStream();

    int sample_rate_hz_;
    int channel_count_;
    int frames_per_buffer_;
    void* stream_ = nullptr;
    std::atomic<bool> recording_{false};
    std::mutex samples_mutex_;
    std::vector<int16_t> samples_;
};

std::filesystem::path writeWaveFile(
    const std::filesystem::path& directory,
    const std::vector<int16_t>& samples,
    int sample_rate_hz,
    int channel_count);
