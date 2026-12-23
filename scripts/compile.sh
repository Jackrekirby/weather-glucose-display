#!/usr/bin/env bash
set -euo pipefail
source "$(dirname "$0")/common.sh"

cli="$(find_arduino_cli)"
fqbn="${ARDUINO_FQBN:-esp32:esp32:esp32c6:CDCOnBoot=cdc}"
build="${BUILD_DIR:-$ROOT/build/firmware}"
log="$(new_log_file compile)"
run_logged "$log" "$cli" compile --fqbn "$fqbn" --build-path "$build" "$SKETCH"
