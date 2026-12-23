#!/usr/bin/env bash
set -euo pipefail
source "$(dirname "$0")/common.sh"

verify_local() {
  host_log info verify tests_started
  "$ROOT/tests/run_tests.sh" || return $?
  host_log info verify python_check_started
  python3 - "$ROOT" <<'PY' || return $?
import ast
from pathlib import Path
import sys

for path in sorted((Path(sys.argv[1]) / "tools").glob("*.py")):
    ast.parse(path.read_text(), filename=str(path))
    print(f"Syntax OK: {path.name}")
PY
  host_log info verify compile_started
  "$ROOT/scripts/compile.sh"
}
run_logged "$(new_log_file verify)" verify_local
