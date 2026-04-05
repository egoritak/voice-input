# Voice Paste

Press a shortcut, speak, press the shortcut again, and the transcript is:

- sent to OpenAI speech-to-text
- copied to the clipboard
- pasted into the currently focused app when a paste backend is available

This project is built for Ubuntu GNOME and uses a GNOME custom shortcut instead of an app-level hotkey listener, which is more reliable on Wayland.

## What it does

The default flow is a toggle:

1. Press `Ctrl+Shift+]` once to start recording.
2. Speak.
3. Press `Ctrl+Shift+]` again to stop recording, transcribe, copy, and paste.

The transcription model defaults to `whisper-1`. You can switch to another supported OpenAI transcription model with `OPENAI_TRANSCRIBE_MODEL`.

## Requirements

- Ubuntu GNOME
- `python3`
- `arecord`
- one clipboard tool: `wl-copy`, `xclip`, or `xsel`
- `OPENAI_API_KEY`

Optional:

- `xdotool` for a stronger paste backend on X11/XWayland

## Setup

```bash
cd /home/egor/projects/voice-input
./scripts/setup.sh
sed -i "s/^OPENAI_API_KEY=.*/OPENAI_API_KEY=your_key_here/" ~/.config/voice-paste/env
.venv/bin/voice-paste doctor
./scripts/install-systemd-user.sh
```

After that, `Ctrl+Shift+]` will run `scripts/voice-paste-trigger`, and the GNOME shortcut will be re-applied automatically on login by a `systemd --user` service.

## Commands

Start or stop the recording flow manually:

```bash
.venv/bin/voice-paste trigger
```

Install or update the GNOME shortcut:

```bash
.venv/bin/voice-paste install-gnome-shortcut
```

Install and enable the persistent user service:

```bash
./scripts/install-systemd-user.sh
```

Use a different keybinding:

```bash
.venv/bin/voice-paste install-gnome-shortcut --binding '<Primary><Alt>v'
```

## Environment

```bash
OPENAI_API_KEY=...
export OPENAI_TRANSCRIBE_MODEL=whisper-1
export OPENAI_TRANSCRIBE_LANGUAGE=en
export OPENAI_TRANSCRIBE_PROMPT='punctuate naturally'
export VOICE_PASTE_MAX_SECONDS=90
```

The runtime reads these from `~/.config/voice-paste/env`.

## Notes

- On Wayland, auto-paste depends on what input-injection path the desktop allows. The tool always copies to the clipboard first, so even when auto-paste is blocked the transcript is preserved.
- The current implementation normalizes line breaks into a single line because the target is usually a text field or chat input.
- The `systemd --user` unit does not keep a daemon running. It restores the shortcut automatically for each graphical session, which is the reliable model on GNOME Wayland.
