#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
test_dir="$(mktemp -d)"
trap 'rm -rf "$test_dir"' EXIT
c++ -std=c++11 -Wall -Wextra -pedantic tests/test_display_core.cpp -o "$test_dir/test_display_core"
"$test_dir/test_display_core"
python3 tests/test_wiring_diagram.py
