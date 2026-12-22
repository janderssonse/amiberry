#!/bin/sh
set -eu
exec python3 "$(dirname "$0")/debugger_quit_test.py" "${AMIBERRY_BIN:?}"
