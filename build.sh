#!/usr/bin/env bash
set -euo pipefail

PROJECT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
MP_DIR="${MP_DIR:-/home/sharil/H2/MP/20261205/micropython}"
EMSDK_DIR="${EMSDK_DIR:-/home/sharil/H2/EMSDK/emsdk}"
VARIANT="${VARIANT:-pyscript}"
BUILD_DIR="${BUILD_DIR:-$PROJECT_DIR/build-$VARIANT}"
JOBS="${JOBS:-$(nproc)}"

if [[ ! -d "$MP_DIR/ports/webassembly" ]]; then
    echo "Error: MicroPython webassembly port not found at: $MP_DIR/ports/webassembly" >&2
    exit 1
fi

if [[ ! -f "$EMSDK_DIR/emsdk_env.sh" ]]; then
    echo "Error: emsdk_env.sh not found at: $EMSDK_DIR/emsdk_env.sh" >&2
    exit 1
fi

# 1. Build mpy-cross if missing
MPY_CROSS="$MP_DIR/mpy-cross/build/mpy-cross"
if [[ ! -x "$MPY_CROSS" ]]; then
    echo "[build] Building mpy-cross..."
    make -C "$MP_DIR/mpy-cross" -j"$JOBS"
else
    echo "[build] Using existing mpy-cross: $MPY_CROSS"
fi

# 2. Load Emscripten toolchain
echo "[build] Sourcing Emscripten environment from $EMSDK_DIR..."
# shellcheck source=/dev/null
source "$EMSDK_DIR/emsdk_env.sh"

# 3. Build ports/webassembly with engine_c as USER_C_MODULES
echo "[build] Compiling MicroPython WASM (VARIANT=$VARIANT) with engine_c..."
make -C "$MP_DIR/ports/webassembly" \
    VARIANT="$VARIANT" \
    BUILD="$BUILD_DIR" \
    USER_C_MODULES="$PROJECT_DIR/engine_c" \
    -j"$JOBS"

# 4. Stage artifacts into web/
cp "$BUILD_DIR/micropython.mjs" "$PROJECT_DIR/web/micropython.mjs"
cp "$BUILD_DIR/micropython.wasm" "$PROJECT_DIR/web/micropython.wasm"
ln -sfn ../python "$PROJECT_DIR/web/python"

echo "[build] Done!"
echo "  WASM: $PROJECT_DIR/web/micropython.wasm"
echo "  JS:   $PROJECT_DIR/web/micropython.mjs"
echo "  Run './run.sh' to start the local web server."
