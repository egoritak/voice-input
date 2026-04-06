# 🎙️ voice-input

Linux hotkey daemon for push-to-talk transcription.

Press the hotkey, speak, press it again, and the app:

- records microphone audio
- sends it to the OpenAI transcription API
- copies the transcript to the clipboard
- pastes it into the focused app
- shows a small waveform overlay while recording

## ✅ Requirements

- Linux
- readable `/dev/input/event*`
- writable `/dev/uinput`
- PortAudio dev package
- `curl`
- clipboard tool:
  `xclip` for X11, or `wl-copy` for Wayland
- X11 display for the waveform overlay (`DISPLAY` must exist)

## 🔐 API key

Create a file with only the raw OpenAI API key:

```bash
mkdir -p ~/.config/voice-input
printf '%s\n' 'your_key_here' > ~/.config/voice-input/openai_api_key
chmod 600 ~/.config/voice-input/openai_api_key
```

Default config expects:

```text
~/.config/voice-input/openai_api_key
```

## 🛠️ Build

```bash
make
```

Output binary:

```text
./voice-input-daemon
```

## ▶️ Run

```bash
./voice-input-daemon --config ./config/voice_input.conf
```

Run in background:

```bash
./voice-input-daemon --config ./config/voice_input.conf &
```

## ⚙️ Config

Default config file: [`config/voice_input.conf`](/home/egor/projects/voice-input/config/voice_input.conf)

Useful defaults:

- `hotkey = CTRL+SHIFT+]`
- `paste_shortcut = CTRL+V`
- `clipboard_backend = auto`
- `auto_paste = true`
- `openai_model = gpt-4o-mini-transcribe`
- `sample_rate_hz = 16000`
- `channel_count = 1`

You can also set:

- `api_key_file`
- `language`
- `temp_directory`

## 🔁 systemd user service

Install and start the user service:

```bash
./scripts/install-systemd-user.sh
```

This creates:

```text
~/.config/systemd/user/voice-input.service
```

The service runs:

```text
voice-input-daemon --config <repo>/config/voice_input.conf
```
