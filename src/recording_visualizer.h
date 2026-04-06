#pragma once

#include <memory>

class RecordingVisualizer {
public:
    RecordingVisualizer();
    ~RecordingVisualizer();

    void start();
    void stop();
    void submitLevel(float level) noexcept;

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};
