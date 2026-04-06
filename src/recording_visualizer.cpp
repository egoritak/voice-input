#include "recording_visualizer.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

namespace {

extern "C" {
struct _XDisplay;
struct _XGC;
using Display = _XDisplay;
using GC = _XGC*;
using XID = unsigned long;
using Window = XID;
using Drawable = XID;
using Atom = unsigned long;
using Bool = int;
struct XRectangle {
    short x;
    short y;
    unsigned short width;
    unsigned short height;
};

Display* XOpenDisplay(const char* display_name);
int XCloseDisplay(Display* display);
int XDefaultScreen(Display* display);
Window XRootWindow(Display* display, int screen_number);
int XDisplayWidth(Display* display, int screen_number);
int XDisplayHeight(Display* display, int screen_number);
unsigned long XBlackPixel(Display* display, int screen_number);
Window XCreateSimpleWindow(
    Display* display,
    Window parent,
    int x,
    int y,
    unsigned int width,
    unsigned int height,
    unsigned int border_width,
    unsigned long border,
    unsigned long background);
GC XCreateGC(Display* display, Drawable drawable, unsigned long valuemask, void* values);
int XFreeGC(Display* display, GC gc);
int XMapRaised(Display* display, Window window);
int XDestroyWindow(Display* display, Window window);
int XSetForeground(Display* display, GC gc, unsigned long foreground);
int XFillRectangle(Display* display, Drawable drawable, GC gc, int x, int y, unsigned int width, unsigned int height);
int XFlush(Display* display);
Atom XInternAtom(Display* display, const char* atom_name, Bool only_if_exists);
int XChangeProperty(
    Display* display,
    Window window,
    Atom property,
    Atom type,
    int format,
    int mode,
    const unsigned char* data,
    int nelements);
void XShapeCombineRectangles(
    Display* display,
    Window dest,
    int dest_kind,
    int x_off,
    int y_off,
    XRectangle* rectangles,
    int n_rectangles,
    int op,
    int ordering);
}

constexpr int kFalse = 0;
constexpr int kPropModeReplace = 0;
constexpr Atom kXAAtom = 4;
constexpr int kShapeBounding = 0;
constexpr int kShapeSet = 0;
constexpr int kShapeInput = 2;
constexpr int kRectanglesUnsorted = 0;

struct MotifWmHints {
    unsigned long flags;
    unsigned long functions;
    unsigned long decorations;
    long input_mode;
    unsigned long status;
};

constexpr unsigned long kMotifHintsDecorations = 1UL << 1;

void setAtoms(Display* display, Window window) {
    const Atom motif_hints_atom = XInternAtom(display, "_MOTIF_WM_HINTS", kFalse);
    if (motif_hints_atom != 0) {
        MotifWmHints hints{};
        hints.flags = kMotifHintsDecorations;
        hints.decorations = 0;
        XChangeProperty(
            display,
            window,
            motif_hints_atom,
            motif_hints_atom,
            32,
            kPropModeReplace,
            reinterpret_cast<const unsigned char*>(&hints),
            5);
    }

    const Atom window_type_atom = XInternAtom(display, "_NET_WM_WINDOW_TYPE", kFalse);
    const Atom dock_atom = XInternAtom(display, "_NET_WM_WINDOW_TYPE_DOCK", kFalse);
    if (window_type_atom != 0 && dock_atom != 0) {
        XChangeProperty(
            display,
            window,
            window_type_atom,
            kXAAtom,
            32,
            kPropModeReplace,
            reinterpret_cast<const unsigned char*>(&dock_atom),
            1);
    }

    const Atom state_atom = XInternAtom(display, "_NET_WM_STATE", kFalse);
    const Atom states[] = {
        XInternAtom(display, "_NET_WM_STATE_ABOVE", kFalse),
        XInternAtom(display, "_NET_WM_STATE_STICKY", kFalse),
        XInternAtom(display, "_NET_WM_STATE_SKIP_TASKBAR", kFalse),
        XInternAtom(display, "_NET_WM_STATE_SKIP_PAGER", kFalse),
    };

    std::vector<Atom> enabled_states;
    for (const Atom atom : states) {
        if (atom != 0) {
            enabled_states.push_back(atom);
        }
    }
    if (state_atom != 0 && !enabled_states.empty()) {
        XChangeProperty(
            display,
            window,
            state_atom,
            kXAAtom,
            32,
            kPropModeReplace,
            reinterpret_cast<const unsigned char*>(enabled_states.data()),
            static_cast<int>(enabled_states.size()));
    }
}

}  // namespace

class RecordingVisualizer::Impl {
public:
    void start() {
        if (render_thread_.joinable()) {
            render_thread_.join();
        }
        if (running_.exchange(true)) {
            return;
        }

        {
            std::lock_guard lock(state_mutex_);
            pending_level_ = 0.0f;
            bars_.assign(kBarCount, 0.0f);
            phase_ = 0.0f;
        }

        render_thread_ = std::thread(&Impl::renderLoop, this);
    }

    void stop() {
        running_ = false;
        if (render_thread_.joinable()) {
            render_thread_.join();
        }
        std::lock_guard lock(state_mutex_);
        bars_.assign(kBarCount, 0.0f);
        pending_level_ = 0.0f;
    }

    void submitLevel(float level) noexcept {
        if (!running_) {
            return;
        }
        level = std::clamp(level, 0.0f, 1.0f);
        std::lock_guard lock(state_mutex_);
        pending_level_ = std::max(pending_level_, level);
    }

private:
    void renderLoop() {
        if (!std::getenv("DISPLAY")) {
            running_ = false;
            return;
        }

        Display* display = XOpenDisplay(nullptr);
        if (!display) {
            running_ = false;
            return;
        }

        const int screen = XDefaultScreen(display);
        const int screen_width = XDisplayWidth(display, screen);
        const int screen_height = XDisplayHeight(display, screen);
        const int width = std::clamp(screen_width * 3 / 5, 420, 1100);
        const int height = 72;
        const int x = std::max(0, (screen_width - width) / 2);
        const int y = std::max(0, (screen_height - height) / 2);

        const Window window = XCreateSimpleWindow(
            display,
            XRootWindow(display, screen),
            x,
            y,
            static_cast<unsigned int>(width),
            static_cast<unsigned int>(height),
            0,
            XBlackPixel(display, screen),
            0x000000);

        setAtoms(display, window);
        XShapeCombineRectangles(display, window, kShapeInput, 0, 0, nullptr, 0, kShapeSet, kRectanglesUnsorted);

        GC gc = XCreateGC(display, window, 0, nullptr);
        XMapRaised(display, window);
        XFlush(display);

        auto next_frame = std::chrono::steady_clock::now();
        float decay_level = 0.0f;

        while (running_) {
            float sample_level = 0.0f;
            std::vector<float> bars_copy;
            {
                std::lock_guard lock(state_mutex_);
                sample_level = pending_level_;
                pending_level_ = 0.0f;

                decay_level = std::max(sample_level, decay_level * 0.86f);
                bars_.erase(bars_.begin());
                bars_.push_back(decay_level);
                bars_copy = bars_;
                phase_ += 0.28f;
            }

            draw(display, window, gc, width, height, bars_copy, phase_);
            next_frame += std::chrono::milliseconds(16);
            std::this_thread::sleep_until(next_frame);
        }

        XFreeGC(display, gc);
        XDestroyWindow(display, window);
        XCloseDisplay(display);
    }

    static void draw(
        Display* display,
        Window window,
        GC gc,
        int width,
        int height,
        const std::vector<float>& bars,
        float phase) {
        const int baseline = height / 2;
        const int padding = 10;
        const int usable_width = std::max(1, width - padding * 2);
        const float amplitude = static_cast<float>(height) * 0.34f;
        constexpr int thickness = 2;

        auto point_for_index = [&](const std::size_t i) {
            const int x = padding + static_cast<int>((usable_width * static_cast<int>(i)) / static_cast<int>(bars.size() - 1));
            const float envelope = bars[i] * amplitude;
            const float wave = std::sin(phase + static_cast<float>(i) * 0.32f);
            const int y = baseline + static_cast<int>(wave * envelope);
            return std::pair<int, int>{x, y};
        };

        std::vector<XRectangle> rects;
        rects.reserve(static_cast<std::size_t>(usable_width * 2));

        for (std::size_t i = 1; i < bars.size(); ++i) {
            const auto [x1, y1] = point_for_index(i - 1);
            const auto [x2, y2] = point_for_index(i);
            const int dx = x2 - x1;
            const int dy = y2 - y1;
            const int steps = std::max(1, std::max(std::abs(dx), std::abs(dy)));

            for (int step = 0; step <= steps; ++step) {
                const float t = static_cast<float>(step) / static_cast<float>(steps);
                const int x = x1 + static_cast<int>(dx * t);
                const int y = y1 + static_cast<int>(dy * t);

                XRectangle rect{};
                rect.x = static_cast<short>(std::clamp(x, 0, std::max(0, width - thickness)));
                rect.y = static_cast<short>(std::clamp(y - thickness / 2, 0, std::max(0, height - thickness)));
                rect.width = static_cast<unsigned short>(thickness);
                rect.height = static_cast<unsigned short>(thickness);
                rects.push_back(rect);
            }
        }

        XShapeCombineRectangles(
            display,
            window,
            kShapeBounding,
            0,
            0,
            rects.empty() ? nullptr : rects.data(),
            static_cast<int>(rects.size()),
            kShapeSet,
            kRectanglesUnsorted);

        XSetForeground(display, gc, 0x4b4b4b);
        XFillRectangle(display, window, gc, 0, 0, static_cast<unsigned int>(width), static_cast<unsigned int>(height));
        XFlush(display);
    }

    static constexpr std::size_t kBarCount = 160;

    std::atomic<bool> running_{false};
    std::thread render_thread_;
    std::mutex state_mutex_;
    std::vector<float> bars_;
    float pending_level_ = 0.0f;
    float phase_ = 0.0f;
};

RecordingVisualizer::RecordingVisualizer()
    : impl_(std::make_unique<Impl>()) {
}

RecordingVisualizer::~RecordingVisualizer() {
    impl_->stop();
}

void RecordingVisualizer::start() {
    impl_->start();
}

void RecordingVisualizer::stop() {
    impl_->stop();
}

void RecordingVisualizer::submitLevel(float level) noexcept {
    impl_->submitLevel(level);
}
