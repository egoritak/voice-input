from __future__ import annotations

import argparse
import ast
import fcntl
import json
import os
import signal
import subprocess
import sys
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Sequence

from openai import OpenAI

APP_NAME = "voice-paste"
SHORTCUT_NAME = "Voice Paste"
STATE_DIR = Path.home() / ".local" / "state" / APP_NAME
SESSION_FILE = STATE_DIR / "session.json"
LOCK_FILE = STATE_DIR / "trigger.lock"
ENV_FILE = Path.home() / ".config" / APP_NAME / "env"


class VoicePasteError(RuntimeError):
    """Raised when the tool cannot complete the request."""


@dataclass
class Session:
    pid: int
    audio_path: str
    started_at: float


def main() -> int:
    parser = build_parser()
    args = parser.parse_args()

    try:
        load_env_file()
        STATE_DIR.mkdir(parents=True, exist_ok=True)
        with LOCK_FILE.open("a+", encoding="utf-8") as lock_handle:
            fcntl.flock(lock_handle.fileno(), fcntl.LOCK_EX)
            return args.func(args)
    except VoicePasteError as exc:
        notify(str(exc), urgent=True)
        print(f"{APP_NAME}: {exc}", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        return 130


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(prog=APP_NAME)
    subparsers = parser.add_subparsers(dest="command", required=True)

    trigger_parser = subparsers.add_parser(
        "trigger",
        help="Toggle recording. First invocation starts recording, second stops and pastes.",
    )
    trigger_parser.set_defaults(func=cmd_trigger)

    install_parser = subparsers.add_parser(
        "install-gnome-shortcut",
        help="Create or update a GNOME custom shortcut that runs the trigger command.",
    )
    install_parser.add_argument(
        "--binding",
        default="<Primary><Shift>bracketright",
        help="GNOME keybinding string. Default: <Primary><Shift>bracketright",
    )
    install_parser.add_argument(
        "--command",
        default=None,
        help="Command for GNOME to run. Defaults to the repo trigger script if available.",
    )
    install_parser.set_defaults(func=cmd_install_gnome_shortcut)

    doctor_parser = subparsers.add_parser("doctor", help="Check local dependencies.")
    doctor_parser.set_defaults(func=cmd_doctor)

    return parser


def cmd_trigger(_: argparse.Namespace) -> int:
    if not SESSION_FILE.exists():
        session = start_recording()
        save_session(session)
        notify("Recording started. Press the shortcut again to stop.")
        return 0

    session = load_session()
    stop_recording(session)
    transcript = transcribe_audio(Path(session.audio_path))
    normalized = normalize_text(transcript)

    if not normalized:
        cleanup_session_files(session)
        notify("Transcription was empty.", urgent=True)
        return 1

    copy_to_clipboard(normalized)
    pasted = try_paste()
    cleanup_session_files(session)

    if pasted:
        notify("Transcription pasted.")
    else:
        notify("Transcription copied to clipboard. Auto-paste was not available.", urgent=True)

    print(normalized)
    return 0


def cmd_install_gnome_shortcut(args: argparse.Namespace) -> int:
    ensure_command("gsettings")

    command = args.command or str(default_trigger_script())
    if not Path(command.split(" ", 1)[0]).exists():
        raise VoicePasteError(
            f"Shortcut command does not exist: {command}. Run scripts/setup.sh first."
        )

    path = ensure_gnome_shortcut_path()
    set_gsettings(
        f"org.gnome.settings-daemon.plugins.media-keys.custom-keybinding:{path}",
        "name",
        SHORTCUT_NAME,
    )
    set_gsettings(
        f"org.gnome.settings-daemon.plugins.media-keys.custom-keybinding:{path}",
        "command",
        command,
    )
    set_gsettings(
        f"org.gnome.settings-daemon.plugins.media-keys.custom-keybinding:{path}",
        "binding",
        args.binding,
    )

    print(f"Installed GNOME shortcut {args.binding} -> {command}")
    return 0


def cmd_doctor(_: argparse.Namespace) -> int:
    checks = [
        ("OPENAI_API_KEY", bool(os.environ.get("OPENAI_API_KEY"))),
        ("arecord", has_command("arecord")),
        ("clipboard backend", bool(detect_clipboard_backend())),
        ("paste backend", bool(detect_paste_backend())),
    ]
    for label, ok in checks:
        print(f"{label}: {'ok' if ok else 'missing'}")
    return 0 if all(ok for _, ok in checks[:3]) else 1


def load_env_file() -> None:
    if not ENV_FILE.exists():
        return

    for raw_line in ENV_FILE.read_text(encoding="utf-8").splitlines():
        line = raw_line.strip()
        if not line or line.startswith("#") or "=" not in line:
            continue
        key, value = line.split("=", 1)
        key = key.strip()
        if not key or key in os.environ:
            continue
        os.environ[key] = value.strip()


def get_model() -> str:
    return os.environ.get("OPENAI_TRANSCRIBE_MODEL", "whisper-1")


def get_language() -> str | None:
    return os.environ.get("OPENAI_TRANSCRIBE_LANGUAGE")


def get_prompt() -> str | None:
    return os.environ.get("OPENAI_TRANSCRIBE_PROMPT")


def get_max_seconds() -> int:
    return int(os.environ.get("VOICE_PASTE_MAX_SECONDS", "90"))


def start_recording() -> Session:
    ensure_command("arecord")
    audio_path = STATE_DIR / f"recording-{int(time.time())}.wav"
    cmd = [
        "arecord",
        "-q",
        "-f",
        "S16_LE",
        "-r",
        "16000",
        "-c",
        "1",
        "--max-file-time",
        str(get_max_seconds()),
        str(audio_path),
    ]
    process = subprocess.Popen(
        cmd,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
        preexec_fn=os.setsid,
    )
    time.sleep(0.15)
    if process.poll() is not None:
        raise VoicePasteError("Recording failed to start. Check that the microphone is available.")
    return Session(pid=process.pid, audio_path=str(audio_path), started_at=time.time())


def stop_recording(session: Session) -> None:
    try:
        os.killpg(session.pid, signal.SIGINT)
    except ProcessLookupError:
        pass

    deadline = time.time() + 5
    while time.time() < deadline:
        if not process_exists(session.pid):
            break
        time.sleep(0.1)

    audio_path = Path(session.audio_path)
    if not audio_path.exists() or audio_path.stat().st_size == 0:
        cleanup_session_file()
        raise VoicePasteError("Recording stopped, but no audio file was captured.")


def transcribe_audio(audio_path: Path) -> str:
    if not os.environ.get("OPENAI_API_KEY"):
        raise VoicePasteError("OPENAI_API_KEY is not set.")

    client = OpenAI()
    with audio_path.open("rb") as handle:
        kwargs = {"model": get_model(), "file": handle}
        language = get_language()
        prompt = get_prompt()
        if language:
            kwargs["language"] = language
        if prompt:
            kwargs["prompt"] = prompt
        response = client.audio.transcriptions.create(**kwargs)
    return getattr(response, "text", "") or ""


def normalize_text(text: str) -> str:
    collapsed_lines = " ".join(part.strip() for part in text.splitlines() if part.strip())
    return " ".join(collapsed_lines.split())


def copy_to_clipboard(text: str) -> None:
    backend = detect_clipboard_backend()
    if not backend:
        raise VoicePasteError("No clipboard backend was found. Install wl-clipboard, xclip, or xsel.")

    if backend == "wl-copy":
        run_command(["wl-copy"], input_text=text)
        return
    if backend == "xclip":
        run_command(["xclip", "-selection", "clipboard"], input_text=text)
        return
    if backend == "xsel":
        run_command(["xsel", "--clipboard", "--input"], input_text=text)
        return
    raise VoicePasteError(f"Unsupported clipboard backend: {backend}")


def try_paste() -> bool:
    backend = detect_paste_backend()
    if backend == "xdotool":
        return run_command(["xdotool", "key", "--clearmodifiers", "ctrl+v"], check=False).returncode == 0
    if backend == "pynput":
        return paste_with_pynput()
    return False


def paste_with_pynput() -> bool:
    try:
        from pynput.keyboard import Controller, Key
    except Exception:
        return False

    try:
        keyboard = Controller()
        keyboard.press(Key.ctrl)
        keyboard.press("v")
        keyboard.release("v")
        keyboard.release(Key.ctrl)
        return True
    except Exception:
        return False


def detect_clipboard_backend() -> str | None:
    if os.environ.get("WAYLAND_DISPLAY") and has_command("wl-copy"):
        return "wl-copy"
    if has_command("xclip"):
        return "xclip"
    if has_command("xsel"):
        return "xsel"
    return None


def detect_paste_backend() -> str | None:
    if has_command("xdotool"):
        return "xdotool"
    return "pynput"


def has_command(name: str) -> bool:
    return subprocess.run(
        ["bash", "-lc", f"command -v {name} >/dev/null 2>&1"],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
        check=False,
    ).returncode == 0


def ensure_command(name: str) -> None:
    if not has_command(name):
        raise VoicePasteError(f"Required command is missing: {name}")


def run_command(
    command: Sequence[str],
    *,
    input_text: str | None = None,
    check: bool = True,
) -> subprocess.CompletedProcess[str]:
    result = subprocess.run(
        command,
        input=input_text,
        text=True,
        capture_output=True,
        check=False,
    )
    if check and result.returncode != 0:
        stderr = result.stderr.strip() or result.stdout.strip() or "unknown error"
        raise VoicePasteError(f"Command failed: {' '.join(command)} ({stderr})")
    return result


def notify(message: str, *, urgent: bool = False) -> None:
    if not has_command("notify-send"):
        return
    urgency = "critical" if urgent else "normal"
    subprocess.run(
        ["notify-send", "--urgency", urgency, SHORTCUT_NAME, message],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
        check=False,
    )


def save_session(session: Session) -> None:
    SESSION_FILE.write_text(json.dumps(session.__dict__), encoding="utf-8")


def load_session() -> Session:
    try:
        data = json.loads(SESSION_FILE.read_text(encoding="utf-8"))
        return Session(**data)
    except Exception as exc:
        cleanup_session_file()
        raise VoicePasteError("Session state is corrupt. Start the recording again.") from exc


def cleanup_session_files(session: Session) -> None:
    cleanup_session_file()
    audio_path = Path(session.audio_path)
    if audio_path.exists():
        audio_path.unlink()


def cleanup_session_file() -> None:
    if SESSION_FILE.exists():
        SESSION_FILE.unlink()


def process_exists(pid: int) -> bool:
    try:
        os.kill(pid, 0)
        return True
    except OSError:
        return False


def default_trigger_script() -> Path:
    project_root = Path(__file__).resolve().parents[2]
    return project_root / "scripts" / "voice-paste-trigger"


def ensure_gnome_shortcut_path() -> str:
    list_schema = "org.gnome.settings-daemon.plugins.media-keys"
    current = run_command(["gsettings", "get", list_schema, "custom-keybindings"]).stdout.strip()
    paths = parse_gsettings_list(current)

    for path in paths:
        name = run_command(
            [
                "gsettings",
                "get",
                f"org.gnome.settings-daemon.plugins.media-keys.custom-keybinding:{path}",
                "name",
            ],
            check=False,
        )
        if name.returncode == 0 and name.stdout.strip().strip("'") == SHORTCUT_NAME:
            return path

    next_index = 0
    while True:
        path = f"/org/gnome/settings-daemon/plugins/media-keys/custom-keybindings/custom{next_index}/"
        if path not in paths:
            paths.append(path)
            set_gsettings_list(list_schema, "custom-keybindings", paths)
            return path
        next_index += 1


def parse_gsettings_list(raw: str) -> list[str]:
    raw = raw.strip()
    if raw.startswith("@as "):
        raw = raw[4:]
    if raw == "[]":
        return []
    try:
        parsed = ast.literal_eval(raw)
    except Exception as exc:
        raise VoicePasteError(f"Could not parse GNOME settings output: {raw}") from exc
    return list(parsed)


def set_gsettings(schema: str, key: str, value: str) -> None:
    escaped = value.replace("\\", "\\\\").replace("'", "\\'")
    run_command(["gsettings", "set", schema, key, f"'{escaped}'"])


def set_gsettings_list(schema: str, key: str, values: Sequence[str]) -> None:
    formatted = "[" + ", ".join(f"'{value}'" for value in values) + "]"
    run_command(["gsettings", "set", schema, key, formatted])


if __name__ == "__main__":
    raise SystemExit(main())
