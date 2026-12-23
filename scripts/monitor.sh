#!/usr/bin/env bash
set -euo pipefail
source "$(dirname "$0")/common.sh"

usage() {
  echo "Usage: $0 [--port PORT] [--file LOG_PATH] [--baud RATE]"
  echo "Defaults: ARDUINO_PORT, BAUD_RATE=115200, timestamped file in LOG_DIR."
}
port="${ARDUINO_PORT:-}"
file=""
baud="${BAUD_RATE:-115200}"
while (($#)); do
  case "$1" in
    --port|--file|--baud)
      (($# >= 2)) || { usage >&2; exit 2; }
      case "$1" in
        --port) port="$2" ;;
        --file) file="$2" ;;
        --baud) baud="$2" ;;
      esac
      shift 2
      ;;
    --help|-h) usage; exit 0 ;;
    *) usage >&2; exit 2 ;;
  esac
done
cli="$(find_arduino_cli)"
if [[ -z "$port" ]]; then
  ports="$("$cli" board list --format json | python3 -c '
import json, sys
data = json.load(sys.stdin)
serial = []
usb = []
for item in data.get("detected_ports", []):
    port = item.get("port", {})
    if port.get("protocol") != "serial" or not port.get("address"):
        continue
    serial.append(port["address"])
    if "USB" in port.get("protocol_label", "").upper() or port.get("properties", {}).get("vid"):
        usb.append(port["address"])
print("\n".join(usb or serial))
')"
  if [[ -z "$ports" || "$ports" == *$'\n'* ]]; then
    host_log error monitor port_required >&2
    "$cli" board list >&2
    exit 1
  fi
  port="$ports"
fi
[[ -n "$file" ]] || file="$(new_log_file serial)"
host_log info monitor started port "$port" baud "$baud"
run_logged "$file" "$cli" monitor --port "$port" --config "baudrate=$baud" --quiet
