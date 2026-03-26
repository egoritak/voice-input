#!/usr/bin/env bash
set -euo pipefail

log() {
    printf '[install] %s\n' "$*"
}

warn() {
    printf '[install] Warning: %s\n' "$*" >&2
}

die() {
    printf '[install] Error: %s\n' "$*" >&2
    exit 1
}

require_cmd() {
    command -v "$1" >/dev/null 2>&1 || die "Missing required command: $1"
}

cpu_count() {
    local count

    if command -v nproc >/dev/null 2>&1; then
        nproc
        return
    fi

    if command -v getconf >/dev/null 2>&1; then
        count=$(getconf _NPROCESSORS_ONLN 2>/dev/null || true)
        if [[ -n "$count" ]]; then
            printf '%s\n' "$count"
            return
        fi
    fi

    printf '1\n'
}

normalize_env_file() {
    local env_file=$1
    local tmp_file

    tmp_file=$(mktemp)
    sed -E 's/^export[[:space:]]+//' "$env_file" > "$tmp_file"
    mv "$tmp_file" "$env_file"
    chmod 600 "$env_file"
}

create_env_file() {
    local env_file=$1
    umask 077

    if [[ -n "${GROQ_API_KEY:-}" ]]; then
        printf 'GROQ_API_KEY=%s\n' "$GROQ_API_KEY" > "$env_file"
        log "Created $env_file from GROQ_API_KEY in the current shell"
        return
    fi

    if [[ -n "${OPENAI_API_KEY:-}" ]]; then
        printf 'OPENAI_API_KEY=%s\n' "$OPENAI_API_KEY" > "$env_file"
        log "Created $env_file from OPENAI_API_KEY in the current shell"
        return
    fi

    cat > "$env_file" <<'EOF'
# Add one API key. Do not use "export" in this file.
GROQ_API_KEY=
# OPENAI_API_KEY=
EOF

    log "Created $env_file template; add an API key before transcribing"
}

SCRIPT_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)
BUILD_DIR="${SCRIPT_DIR}/build"
BUILD_BIN="${BUILD_DIR}/romans_voice_input"
LOCAL_BIN_DIR="${HOME}/.local/bin"
LOCAL_BIN="${LOCAL_BIN_DIR}/romans_voice_input"
CONFIG_HOME="${XDG_CONFIG_HOME:-${HOME}/.config}"
SERVICE_SOURCE="${SCRIPT_DIR}/linux/voice-input.service"
SERVICE_DIR="${CONFIG_HOME}/systemd/user"
SERVICE_FILE="${SERVICE_DIR}/voice-input.service"
ENV_DIR="${CONFIG_HOME}/voice-input"
ENV_FILE="${ENV_DIR}/env"
JOBS=${JOBS:-$(cpu_count)}

require_cmd cmake
require_cmd systemctl
require_cmd sed
require_cmd install

if [[ ! -f "${SCRIPT_DIR}/CMakeLists.txt" ]]; then
    die "Run this script from the repository checkout"
fi

if ! systemctl --user show-environment >/dev/null 2>&1; then
    die "systemd --user is not available. Run this script from your logged-in graphical session."
fi

if [[ -e /etc/systemd/system/Voice-Input.service ]]; then
    warn "Found /etc/systemd/system/Voice-Input.service. Stop and disable it to avoid conflicts:"
    warn "  sudo systemctl disable --now Voice-Input.service"
fi

log "Configuring build in ${BUILD_DIR}"
cmake -S "$SCRIPT_DIR" -B "$BUILD_DIR"

log "Building romans_voice_input with ${JOBS} job(s)"
cmake --build "$BUILD_DIR" -j "$JOBS"

[[ -x "$BUILD_BIN" ]] || die "Build finished but ${BUILD_BIN} was not created"

log "Installing binary to ${LOCAL_BIN}"
mkdir -p "$LOCAL_BIN_DIR"
install -m 0755 "$BUILD_BIN" "$LOCAL_BIN"

log "Installing user service to ${SERVICE_FILE}"
mkdir -p "$SERVICE_DIR"
install -m 0644 "$SERVICE_SOURCE" "$SERVICE_FILE"

mkdir -p "$ENV_DIR"
if [[ -f "$ENV_FILE" ]]; then
    normalize_env_file "$ENV_FILE"
    log "Keeping existing ${ENV_FILE}"
else
    create_env_file "$ENV_FILE"
fi

log "Reloading systemd user units"
systemctl --user daemon-reload

log "Enabling voice-input.service"
systemctl --user enable voice-input.service

log "Restarting voice-input.service"
systemctl --user restart voice-input.service

if systemctl --user is-active --quiet voice-input.service; then
    log "voice-input.service is active"
else
    die "voice-input.service did not start successfully"
fi

if grep -Eq '^(GROQ_API_KEY|OPENAI_API_KEY)=$' "$ENV_FILE"; then
    warn "No API key is configured yet in ${ENV_FILE}"
fi

log "Done"
log "Status: systemctl --user status voice-input.service --no-pager"
log "Logs:   journalctl --user -u voice-input.service -n 50 --no-pager"
