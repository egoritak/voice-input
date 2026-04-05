#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
VENV_DIR="$ROOT_DIR/.venv"
CONFIG_DIR="${HOME}/.config/voice-paste"

python3 -m venv "$VENV_DIR"
"$VENV_DIR/bin/pip" install --upgrade pip
"$VENV_DIR/bin/pip" install -e "$ROOT_DIR"

mkdir -p "$CONFIG_DIR"
if [[ ! -f "$CONFIG_DIR/env" ]]; then
  cp "$ROOT_DIR/config/env.example" "$CONFIG_DIR/env"
fi

cat <<EOF
Setup complete.

Next steps:
1. Edit $CONFIG_DIR/env and set OPENAI_API_KEY=...
2. $ROOT_DIR/.venv/bin/voice-paste doctor
3. $ROOT_DIR/scripts/install-systemd-user.sh
EOF
