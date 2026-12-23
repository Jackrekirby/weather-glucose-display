#!/usr/bin/env bash
set -euo pipefail
source "$(dirname "$0")/common.sh"

cli="$(find_arduino_cli)"
"$cli" board list
