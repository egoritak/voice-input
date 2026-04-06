#include "audio_recorder.h"

#include <chrono>
#include <fstream>
#include <iomanip>
#include <portaudio.h>
#include <sstream>
#include <stdexcept>

namespace {

PaStream* asStream(void* stream) {
    return static_cast<PaStream*>(stream);
}

void checkPortAudio(const PaError error, const std::string& context) {
    if (error != paNoError) {
        throw std::runtime_error(context + ": " + Pa_GetErrorText(error));
    }
}

}  // namespace

AudioRecorder::AudioRecorder(
    const int sample_rate_hz,
    const int channel_count,
    const int frames_per_buffer,
    std::function<void(float)> level_callback)
    : sample_rate_hz_(sample_rate_hz),
      channel_count_(channel_count),
      frames_per_buffer_(frames_per_buffer),
      level_callback_(std::move(level_callback)) {
    checkPortAudio(Pa_Initialize(), "Pa_Initialize failed");
}

AudioRecorder::~AudioRecorder() {
    try {
        if (isRecording()) {
            stop();
        }
    } catch (...) {
    }
    closeStream();
    Pa_Terminate();
}

void AudioRecorder::start() {
    if (recording_) {
        throw std::runtime_error("Recording is already in progress");
    }

    {
        std::lock_guard lock(samples_mutex_);
        samples_.clear();
    }

    const PaDeviceIndex device = Pa_GetDefaultInputDevice();
    if (device == paNoDevice) {
        throw std::runtime_error("No default microphone/input device is available");
    }

    PaStreamParameters input_parameters{};
    input_parameters.device = device;
    input_parameters.channelCount = channel_count_;
    input_parameters.sampleFormat = paInt16;
    input_parameters.suggestedLatency = Pa_GetDeviceInfo(device)->defaultLowInputLatency;

    recording_ = true;
    PaStream* raw_stream = nullptr;
    checkPortAudio(Pa_OpenStream(
        &raw_stream,
        &input_parameters,
        nullptr,
        sample_rate_hz_,
        static_cast<unsigned long>(frames_per_buffer_),
        paClipOff,
        &AudioRecorder::recordCallback,
        this), "Pa_OpenStream failed");
    stream_ = raw_stream;

    checkPortAudio(Pa_StartStream(asStream(stream_)), "Pa_StartStream failed");
}

std::vector<int16_t> AudioRecorder::stop() {
    if (!recording_) {
        return {};
    }

    recording_ = false;
    if (stream_) {
        checkPortAudio(Pa_StopStream(asStream(stream_)), "Pa_StopStream failed");
    }
    closeStream();

    std::lock_guard lock(samples_mutex_);
    return samples_;
}

bool AudioRecorder::isRecording() const noexcept {
    return recording_.load();
}

int AudioRecorder::recordCallback(
    const void* input_buffer,
    void*,
    const unsigned long frames_per_buffer,
    const PaStreamCallbackTimeInfo*,
    const PaStreamCallbackFlags,
    void* user_data) {
    auto* recorder = static_cast<AudioRecorder*>(user_data);
    if (!recorder->recording_) {
        return paComplete;
    }

    if (!input_buffer) {
        return paContinue;
    }

    const auto* samples = static_cast<const int16_t*>(input_buffer);
    const std::size_t sample_count = static_cast<std::size_t>(frames_per_buffer) *
                                     static_cast<std::size_t>(recorder->channel_count_);

    float peak = 0.0f;
    for (std::size_t i = 0; i < sample_count; ++i) {
        const float normalized = std::abs(static_cast<int>(samples[i])) / 32768.0f;
        if (normalized > peak) {
            peak = normalized;
        }
    }

    std::lock_guard lock(recorder->samples_mutex_);
    recorder->samples_.insert(recorder->samples_.end(), samples, samples + sample_count);
    if (recorder->level_callback_) {
        recorder->level_callback_(peak);
    }
    return paContinue;
}

void AudioRecorder::closeStream() {
    if (!stream_) {
        return;
    }
    Pa_CloseStream(asStream(stream_));
    stream_ = nullptr;
}

std::filesystem::path writeWaveFile(
    const std::filesystem::path& directory,
    const std::vector<int16_t>& samples,
    const int sample_rate_hz,
    const int channel_count) {
    std::filesystem::create_directories(directory);

    const auto now = std::chrono::system_clock::now();
    const auto seconds = std::chrono::time_point_cast<std::chrono::seconds>(now);
    const auto millis = std::chrono::duration_cast<std::chrono::milliseconds>(now - seconds).count();
    const std::time_t time = std::chrono::system_clock::to_time_t(now);
    std::tm tm = *std::localtime(&time);

    std::ostringstream name;
    name << "voice-input-"
         << std::put_time(&tm, "%Y%m%d-%H%M%S")
         << '-' << millis << ".wav";

    const auto path = directory / name.str();
    std::ofstream output(path, std::ios::binary);
    if (!output) {
        throw std::runtime_error("Failed to create audio file: " + path.string());
    }

    const std::uint16_t bits_per_sample = 16;
    const std::uint32_t byte_rate = static_cast<std::uint32_t>(sample_rate_hz * channel_count * bits_per_sample / 8);
    const std::uint16_t block_align = static_cast<std::uint16_t>(channel_count * bits_per_sample / 8);
    const std::uint32_t data_size = static_cast<std::uint32_t>(samples.size() * sizeof(int16_t));
    const std::uint32_t riff_size = 36 + data_size;

    output.write("RIFF", 4);
    output.write(reinterpret_cast<const char*>(&riff_size), sizeof(riff_size));
    output.write("WAVE", 4);
    output.write("fmt ", 4);

    const std::uint32_t fmt_size = 16;
    const std::uint16_t audio_format = 1;
    const std::uint16_t channels = static_cast<std::uint16_t>(channel_count);
    const std::uint32_t sample_rate = static_cast<std::uint32_t>(sample_rate_hz);

    output.write(reinterpret_cast<const char*>(&fmt_size), sizeof(fmt_size));
    output.write(reinterpret_cast<const char*>(&audio_format), sizeof(audio_format));
    output.write(reinterpret_cast<const char*>(&channels), sizeof(channels));
    output.write(reinterpret_cast<const char*>(&sample_rate), sizeof(sample_rate));
    output.write(reinterpret_cast<const char*>(&byte_rate), sizeof(byte_rate));
    output.write(reinterpret_cast<const char*>(&block_align), sizeof(block_align));
    output.write(reinterpret_cast<const char*>(&bits_per_sample), sizeof(bits_per_sample));

    output.write("data", 4);
    output.write(reinterpret_cast<const char*>(&data_size), sizeof(data_size));
    output.write(reinterpret_cast<const char*>(samples.data()), static_cast<std::streamsize>(data_size));
    return path;
}
