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

### Linux Quick Install

After cloning the repository, run:

```bash
./install.sh
```

The installer will:
- build the app with CMake
- install the binary to `~/.local/bin/romans_voice_input`
- install the user service to `~/.config/systemd/user/voice-input.service`
- create or reuse `~/.config/voice-input/env`
- enable and start `voice-input.service`

If you already have an API key in your shell, you can pass it into the installer:

```bash
GROQ_API_KEY=your-api-key-here ./install.sh
# or
OPENAI_API_KEY=your-api-key-here ./install.sh
```

If you pull new code later, rerun the installer:

```bash
./install.sh
```

### Linux User Service

Use the user service for login-time startup on Linux. Do not create a system-wide service in `/etc/systemd/system` for this app, because it needs your graphical user session.

If you previously created a broken system service, stop it first:

```bash
sudo systemctl stop Voice-Input.service
```

The user service reads the API key from `~/.config/voice-input/env`. This file must contain plain `KEY=value` lines without `export`:

```bash
mkdir -p ~/.config/voice-input
cat > ~/.config/voice-input/env <<'EOF'
GROQ_API_KEY=your-api-key-here
# or
OPENAI_API_KEY=your-api-key-here
EOF
```

If you do not want to use `./install.sh`, the manual install steps are:

```bash
mkdir -p ~/.local/bin
cp build/romans_voice_input ~/.local/bin/romans_voice_input
mkdir -p ~/.config/systemd/user
cp linux/voice-input.service ~/.config/systemd/user/voice-input.service
systemctl --user daemon-reload
systemctl --user enable --now voice-input.service
```

Verify that it is running:

```bash
systemctl --user status voice-input.service --no-pager
journalctl --user -u voice-input.service -n 50 --no-pager
```

Later, use these commands to repeat the same actions:

```bash
# start
systemctl --user start voice-input.service

# stop
systemctl --user stop voice-input.service

# restart after changing ~/.config/voice-input/env
systemctl --user restart voice-input.service

# start automatically after login
systemctl --user enable voice-input.service

# disable automatic start
systemctl --user disable voice-input.service
```

## Usage

### Starting/Stopping Recording

- **Hotkey**: `Super+]` starts/stops recording
- **Ubuntu/Linux Wayland**: `Super+]` works when the app is focused; system-wide global hotkeys depend on desktop support
- **Signal**: `kill -SIGUSR1 <PID>` to trigger recording  
- **Menu Bar**: System tray icon for microphone selection and controls

### Window Visibility

Control window visibility via **"Always Show Window"** checkbox in the system tray menu:
- **Checked (default)**: Window always visible in top-right corner showing status, volume meter
- **Unchecked**: Window hidden, tray icon color provides feedback (grey=ready, red=recording, yellow=processing)
- Closing window (X button) automatically unchecks "Always Show Window"

### Recording Workflow

1. Start recording via `Super+]`, the tray menu, or `kill -SIGUSR1 <PID>`
2. Press again to stop and transcribe
3. Press `Esc` to cancel (only works while recording/transcribing)
4. Transcribed text is copied to the clipboard automatically
5. On macOS and Linux X11 with `xdotool` installed, the app also tries to auto-paste into the active application

## Configuration

When launching from a terminal, set the API key in your shell:
```bash
export GROQ_API_KEY="your-api-key-here"
# or
export OPENAI_API_KEY="your-api-key-here"
```

When using the Linux user service, put the key in `~/.config/voice-input/env` as:

```bash
GROQ_API_KEY=your-api-key-here
```

Do not use `export` in that file.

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
