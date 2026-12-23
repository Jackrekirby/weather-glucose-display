#!/usr/bin/env bash
set -euo pipefail
source "$(dirname "$0")/common.sh"

port="${ARDUINO_PORT:-}"
baud="${BAUD_RATE:-115200}"
serial_log=""
usage() {
  echo "Usage: $0 [--port PORT] [--file SERIAL_LOG] [--baud RATE]"
  echo "Select the board with --port or ARDUINO_PORT."
}
while (($#)); do
  case "$1" in
    --port|--file|--baud)
      (($# >= 2)) || { usage >&2; exit 2; }
      case "$1" in
        --port) port="$2" ;;
        --file) serial_log="$2" ;;
        --baud) baud="$2" ;;
      esac
      shift 2 ;;
    --help|-h) usage; exit 0 ;;
    *) usage >&2; exit 2 ;;
  esac
done
if [[ -z "$port" ]]; then
  host_log error deploy port_required >&2
  exit 2
fi

deploy() {
  host_log info deploy verify_started
  "$ROOT/scripts/verify.sh" || return $?
  host_log info deploy upload_started port "$port"
  "$ROOT/scripts/upload.sh" --port "$port" --skip-compile || return $?
  host_log info deploy monitor_started
  local args=(--port "$port" --baud "$baud")
  if [[ -n "$serial_log" ]]; then args+=(--file "$serial_log"); fi
  "$ROOT/scripts/monitor.sh" "${args[@]}"
}
run_logged "$(new_log_file deploy)" deploy
