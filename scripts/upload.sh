#!/usr/bin/env bash
set -euo pipefail
source "$(dirname "$0")/common.sh"

port="${ARDUINO_PORT:-}"
skip_compile=false
usage() {
  echo "Usage: $0 [--port PORT] [--skip-compile]"
  echo "Set ARDUINO_PORT to select the board by default."
  echo "--skip-compile uploads the existing build."
}
while (($#)); do
  case "$1" in
    --port|-p)
      (($# >= 2)) || { usage >&2; exit 2; }
      port="$2"
      shift 2
      ;;
    --skip-compile) skip_compile=true; shift ;;
    --help|-h) usage; exit 0 ;;
    *) usage >&2; exit 2 ;;
  esac
done
if [[ -z "$port" ]]; then
  host_log error upload port_required >&2
  echo "Use ./scripts/ports.sh to list ports." >&2
  exit 2
fi

cli="$(find_arduino_cli)"
fqbn="${ARDUINO_FQBN:-esp32:esp32:esp32c6:CDCOnBoot=cdc,PartitionScheme=custom}"
build="${BUILD_DIR:-$ROOT/build/firmware}"
if [[ "$skip_compile" == false ]]; then
  host_log info upload compile_started fqbn "$fqbn" port "$port"
  "$ROOT/scripts/compile.sh"
elif [[ ! -f "$build/weather_glucose_display.ino.bin" ]]; then
  host_log error upload build_missing path "$build" >&2
  exit 1
fi
run_logged "$(new_log_file upload)" "$cli" upload --fqbn "$fqbn" \
  --port "$port" --input-dir "$build" "$SKETCH"
