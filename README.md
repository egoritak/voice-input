# Voice Input Recorder

Audio recording and transcription tool for macOS and Ubuntu/Linux.

## Installation

### Prerequisites

```bash
# macOS
brew install qt portaudio lame cmake

# Ubuntu
sudo apt-get install qt6-base-dev qt6-base-dev-tools libqt6network6 portaudio19-dev libmp3lame-dev cmake
```

### Build

```bash
mkdir -p build
cd build
cmake ..
cmake --build . -j$(nproc 2>/dev/null || sysctl -n hw.ncpu)
```

### Run

```bash
# Linux / generic build tree
./build/romans_voice_input

# macOS app bundle
./build/romans_voice_input.app/Contents/MacOS/romans_voice_input
```

## Usage

### Starting/Stopping Recording

- **macOS Global Hotkey**: `Option+Space` to start/stop recording
- **Ubuntu/Linux**: use the tray icon's `Start Recording` action or `kill -SIGUSR1 <PID>`
- **Signal**: `kill -SIGUSR1 <PID>` to trigger recording  
- **Menu Bar**: System tray icon for microphone selection and controls

### Window Visibility

Control window visibility via **"Always Show Window"** checkbox in the system tray menu:
- **Checked (default)**: Window always visible in top-right corner showing status, volume meter
- **Unchecked**: Window hidden, tray icon color provides feedback (grey=ready, red=recording, yellow=processing)
- Closing window (X button) automatically unchecks "Always Show Window"

### Recording Workflow

1. Start recording via `Option+Space` on macOS, the tray menu on Ubuntu/Linux, or `kill -SIGUSR1 <PID>`
2. Press again to stop and transcribe
3. Press `Esc` to cancel (only works while recording/transcribing)
4. Transcribed text is copied to the clipboard automatically
5. On macOS and Linux X11 with `xdotool` installed, the app also tries to auto-paste into the active application

## Configuration

Set environment variable for API key:
```bash
export GROQ_API_KEY="your-api-key-here"
# or
export OPENAI_API_KEY="your-api-key-here"
```

Edit `src/config/config.h` to configure API endpoint, model, and audio settings.

---

## Implementation Details

### Simplified Window Management

The application uses a **user-controlled visibility model** with no complex show/hide logic:

**Key Implementation:**
- Window flags: `Qt::Window | Qt::WindowStaysOnTopHint`
- Single source of truth: `m_alwaysShowWindow` boolean controlled by tray menu checkbox
- Window positioned once at startup (top-right corner), never repositioned
- No `activateWindow()`, `raise()`, or focus manipulation calls
- Window accepts keyboard input when visible (normal Qt behavior)

**Window States:**
- **Always Visible**: Window shows recording status, volume meter, and "Ready" state
- **Always Hidden**: Recording works normally, tray icon provides visual feedback
- Volume bar automatically hidden when not recording

**Benefits:**
- Simple, predictable behavior
- User controls window visibility via tray menu
- No focus stealing issues
- Works reliably across macOS and Linux desktops with tray support
- Keyboard shortcuts (Esc) work when window is visible

**Files Modified:**
- `src/ui/mainwindow.h`: Added `m_showWindowAction` and `m_alwaysShowWindow`
- `src/ui/mainwindow.cpp`: Removed all dynamic show/hide logic, simplified event handlers
- `main.cpp`: Removed show() calls from signal handler
