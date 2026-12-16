#!/usr/bin/env bash
set -euo pipefail

PROJECT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PORT="${PORT:-8000}"

if [[ ! -f "$PROJECT_DIR/web/micropython.mjs" || ! -f "$PROJECT_DIR/web/micropython.wasm" ]]; then
    echo "Error: web/micropython.mjs or web/micropython.wasm not found." >&2
    echo "Run ./build.sh first to compile the MicroPython WASM runtime." >&2
    exit 1
fi

ln -sfn ../python "$PROJECT_DIR/web/python"

echo "Serving MP-WASM 2D Engine at: http://localhost:${PORT}/"
echo "Press Ctrl+C to stop."
exec python3 -m http.server "$PORT" --directory "$PROJECT_DIR/web"
