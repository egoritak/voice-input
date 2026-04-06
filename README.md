# voice-input

`voice-input-daemon` is a Linux background application written in C++ that:

1. Waits for a global hotkey.
2. Starts recording microphone audio when the hotkey is pressed.
3. Shows a centered live waveform overlay while recording is active.
4. Stops recording on the next hotkey press.
5. Sends the audio to the OpenAI Transcription API.
6. Copies the transcript to the clipboard and pastes it into the currently focused app.

The default hotkey is `Ctrl+Shift+]`, and it is configurable in [`config/voice_input.conf`](/home/egor/projects/voice-input/config/voice_input.conf).

## Requirements

- Linux with readable `/dev/input/event*` devices and writable `/dev/uinput`
- PortAudio runtime and headers
- `curl`
- One clipboard helper: `xclip` for X11 sessions, or `wl-copy` from `wl-clipboard` for Wayland sessions
- A file containing only the raw OpenAI API key, referenced by `api_key_file`
- For the waveform overlay: an available X11 display, including XWayland sessions where `DISPLAY` is set

## Build

```bash
make
```

If you prefer CMake and have it installed:

```bash
cmake -S . -B build
cmake --build build -j
```

## Run

Create an API key file first:

```bash
mkdir -p ~/.config/voice-input
printf '%s\n' 'your_key_here' > ~/.config/voice-input/openai_api_key
chmod 600 ~/.config/voice-input/openai_api_key
```

Then run:

```bash
./voice-input-daemon --config ./config/voice_input.conf
```

Run it in the background with:

```bash
./voice-input-daemon --config ./config/voice_input.conf &
```

## Configuration

Edit [`config/voice_input.conf`](/home/egor/projects/voice-input/config/voice_input.conf):

- `hotkey`: the record toggle hotkey. Example: `CTRL+SHIFT+]`, `ALT+SPACE`
- `paste_shortcut`: what the app synthesizes after it updates the clipboard
- `clipboard_backend`: `auto`, `xclip`, or `wl-copy`
- `openai_model`: defaults to `gpt-4o-mini-transcribe`
- `api_key_file`: path to a file that contains only the raw OpenAI API key

## systemd user service

An installer script is included:

```bash
./scripts/install-systemd-user.sh
```

It writes a user service that points to the binary in this repo, reloads the user manager, and starts the daemon.

## Notes

- The app uses the official OpenAI transcription endpoint at `POST /v1/audio/transcriptions`.
- The default model is `gpt-4o-mini-transcribe`, which OpenAI currently documents as a speech-to-text model available on the transcription endpoint:
  https://developers.openai.com/api/docs/models/gpt-4o-mini-transcribe
  https://developers.openai.com/api/reference/overview
