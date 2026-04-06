#!/usr/bin/env bash
set -euo pipefail

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
service_dir="${HOME}/.config/systemd/user"
service_path="${service_dir}/voice-input.service"

if [[ ! -x "${repo_root}/voice-input-daemon" ]]; then
  make -C "${repo_root}"
fi

mkdir -p "${service_dir}"

cat >"${service_path}" <<EOF
[Unit]
Description=Voice input hotkey daemon
After=default.target

[Service]
Type=simple
WorkingDirectory=${repo_root}
ExecStart=${repo_root}/voice-input-daemon --config ${repo_root}/config/voice_input.conf
Restart=on-failure
RestartSec=2

[Install]
WantedBy=default.target
EOF

systemctl --user import-environment DISPLAY WAYLAND_DISPLAY XAUTHORITY DBUS_SESSION_BUS_ADDRESS OPENAI_API_KEY PATH || true
systemctl --user daemon-reload
systemctl --user enable --now voice-input.service

echo "Installed and started user service: ${service_path}"
