You are a top 1% expert in MicroPython, JS, WSAM

Build a lightweight 2D browser game engine powered by MicroPython compiled to WebAssembly (`ports/webassembly`).

### Project Architecture & Requirements

1. **Directory Structure**
   - `engine_c/`: Custom MicroPython C user module (`engine_core.c` + `micropython.mk`) compiled into the WASM binary via `USER_C_MODULES`.
   - `python/`: Core Python engine framework (`engine.py`, `entity.py`, `input.py`) plus a playable demo game (`main.py`) mounted into MicroPython's virtual filesystem.
   - `web/`: Browser host (`index.html`, `runner.js`) that initializes `micropython.mjs`, manages the HTML5 `<canvas>`, handles input events, and drives the `requestAnimationFrame` loop.
   - `build.sh`: Automated build script that builds `mpy-cross` (if missing) and compiles `ports/webassembly` with `USER_C_MODULES` pointing to `engine_c/`.

2. **C User Module (`engine_core`)**
   - Implement a high-performance flat command buffer (e.g., `float`/`int32` array) in C so Python can queue draw commands (`clear`, `rect`, `circle`, `sprite`) without crossing the WASM-to-JS bridge on every draw call.
   - Expose functions to Python to push draw commands, clear the buffer, and return the memory pointer/length so JavaScript can read the buffer directly via `HEAPF32`/`HEAP32` once per frame.
   - Include fast C helpers for AABB collision detection and vector math.

3. **Python Engine Layer**
   - Provide a clean `Game` base class with `init()`, `update(dt)`, and `draw()` lifecycle hooks.
   - Provide an `Input` API that reads keyboard/mouse state passed from JS without per-frame allocations.
   - Keep the 60 FPS update/draw path allocation-light to prevent MicroPython garbage collection micro-stutters.

4. **JavaScript Host & Renderer**
   - Load `micropython.mjs` and mount the `python/` directory onto MicroPython's virtual filesystem (`mp.FS`).
   - Run `requestAnimationFrame`, passing delta time (`dt`) and current input bitmasks/arrays into Python, then reading the C draw buffer to batch-render onto a 2D `<canvas>`.
   - Include a live debug overlay showing FPS and active entity count.

5. **Playable Verification Demo**
   - Build a simple playable demo in `python/main.py` (e.g., a player character moving with WASD/Arrow keys, collecting items, and colliding with obstacles) to verify the C module, Python engine, and JS canvas renderer end-to-end.

My local workspace
- micropython, /home/sharil/H2/MP/20261205/micropython
- emsdk, /home/sharil/H2/EMSDK/emsdk

Start by inspecting my local workspace, then scaffold the project files and build script.

I will build and run test manually. Just provide build script and run script.

