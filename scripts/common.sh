#!/usr/bin/env bash
# Shared paths and Arduino CLI discovery for the project scripts.
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SKETCH="$ROOT/firmware/weather_glucose_display"
LOG_DIR="${LOG_DIR:-$ROOT/logs}"

# Emit logfmt-style records for messages produced by the scripts.
host_log() {
  local level="$1" component="$2" event="$3" key value
  shift 3
  printf 'timestamp=%s level=%s component=%s event=%s' "$(date -u '+%Y-%m-%dT%H:%M:%SZ')" "$level" "$component" "$event"
  while (($# >= 2)); do
    key="$1"
    value="$2"
    shift 2
    value="${value//\\/\\\\}"
    value="${value//\"/\\\"}"
    value="${value//$'\n'/\\n}"
    value="${value//$'\r'/\\r}"
    value="${value//$'\t'/\\t}"
    printf ' %s="%s"' "$key" "$value"
  done
  printf '\n'
}

find_arduino_cli() {
  if [[ -n "${ARDUINO_CLI:-}" ]]; then
    command -v "$ARDUINO_CLI" || { host_log error cli not_found executable "$ARDUINO_CLI" >&2; return 1; }
  elif command -v arduino-cli >/dev/null 2>&1; then
    command -v arduino-cli
  elif [[ -x "/Applications/Arduino IDE.app/Contents/Resources/app/lib/backend/resources/arduino-cli" ]]; then
    printf '%s\n' "/Applications/Arduino IDE.app/Contents/Resources/app/lib/backend/resources/arduino-cli"
  else
    host_log error cli not_found hint "Install arduino-cli or set ARDUINO_CLI" >&2
    return 1
  fi
}

new_log_file() {
  mkdir -p "$LOG_DIR"
  printf '%s/%s-%s-%s.log\n' "$LOG_DIR" "$1" "$(date '+%Y%m%d-%H%M%S')" "$$"
}

run_logged() {
  local file="$1"
  shift
  mkdir -p "$(dirname "$file")"
  host_log info logging file_opened path "$file"
  "$@" 2>&1 | tee -a "$file"
}
