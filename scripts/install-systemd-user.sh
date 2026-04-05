#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
UNIT_SRC="$ROOT_DIR/systemd/voice-paste-session.service"
UNIT_DIR="${HOME}/.config/systemd/user"
UNIT_DST="$UNIT_DIR/voice-paste-session.service"
CONFIG_DIR="${HOME}/.config/voice-paste"

mkdir -p "$UNIT_DIR" "$CONFIG_DIR"
install -m 0644 "$UNIT_SRC" "$UNIT_DST"

if [[ ! -f "$CONFIG_DIR/env" ]]; then
  cp "$ROOT_DIR/config/env.example" "$CONFIG_DIR/env"
fi

systemctl --user daemon-reload
systemctl --user enable --now voice-paste-session.service

echo "Installed and enabled voice-paste-session.service"
echo "Edit ${CONFIG_DIR}/env to set OPENAI_API_KEY before using the shortcut."
