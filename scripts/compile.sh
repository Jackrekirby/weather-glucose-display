#!/usr/bin/env bash
set -euo pipefail
source "$(dirname "$0")/common.sh"

cli="$(find_arduino_cli)"
fqbn="${ARDUINO_FQBN:-esp32:esp32:esp32c6:CDCOnBoot=cdc,PartitionScheme=custom}"
build="${BUILD_DIR:-$ROOT/build/firmware}"
log="$(new_log_file compile)"
run_logged "$log" "$cli" compile --fqbn "$fqbn" --build-path "$build" "$SKETCH"

if [[ "$fqbn" == *"PartitionScheme=custom"* ]]; then
  image="$build/weather_glucose_display.ino.bin"
  image_bytes="$(wc -c < "$image")"
  app_limit=2097152
  if ((image_bytes > app_limit)); then
    host_log error compile app_partition_overflow image_bytes "$image_bytes" limit_bytes "$app_limit" >&2
    exit 1
  fi
  host_log info compile app_partition_check image_bytes "$image_bytes" limit_bytes "$app_limit"
fi
