# MP-WASM: 2D Browser Game Engine in MicroPython + WebAssembly

A lightweight 60 FPS 2D browser game engine powered by **MicroPython compiled to WebAssembly** (`ports/webassembly`), a custom C user module (`engine_core`), and an HTML5 `<canvas>` renderer.

---

## Why This Repo Exists

I knew next to nothing about MicroPython's `ports/webassembly`, so I decided to spend an afternoon learning how it works by building a real, non-trivial project from scratch.

There has been plenty of discussion on forums lately about AI-assisted software development—people can have opinions either way. Personally, I treat AI as a practical productivity and learning tool, and it has become genuinely great across all kinds of MicroPython work. 

This repository captures the entire afternoon workflow built with the **`agy` CLI** running **Gemini 4 Hydrogen**, from initial prompt to working WASM binary, debugging, and documentation.

I hope this repo is useful if you want to explore `ports/webassembly`, custom MicroPython C user modules (`USER_C_MODULES`), or an open example of an AI-assisted learning workflow!

---

## Quick Start

The compiled WebAssembly artifacts are already staged under [`web/`](web/), so you can try the game immediately:

```bash
./run.sh
```

Then open **http://localhost:8000/** in your browser.

### Controls (Playable Demo)

| Input | Action |
|---|---|
| `WASD` / `Arrow` keys | Move player |
| `Space` | Dash boost |
| Left Click | Emit pointer pulse |
| `P` | Pause / Resume |
| `R` | Reset game |

---

## Rebuilding from Source

If you want to modify [`engine_c/engine_core.c`](engine_c/engine_core.c) or recompile MicroPython WASM yourself, [`build.sh`](build.sh) automates building `mpy-cross` (if missing), loading Emscripten, compiling `ports/webassembly`, and staging `micropython.mjs` and `micropython.wasm` into `web/`.

Note that the default paths in `build.sh` reflect my local Linux environment, and you can override them via environment variables:

```bash
MP_DIR=/path/to/micropython \
EMSDK_DIR=/path/to/emsdk \
VARIANT=pyscript \
./build.sh
```

---

## Repository Guide

### Learning & Workflow Artifacts
- [`REQ.md`](REQ.md) — The original specification prompt used to kick off the project.
- [`Log.md`](Log.md) — A copy-and-paste log of my interactive session with `agy`.
- [`TUTORIAL.md`](TUTORIAL.md) — Detailed walkthrough of WASM, `ports/webassembly`, `build.sh`/`run.sh`, the `engine_core` C API, the Python layer, and `web/`.
- [`TUTORIAL.pdf`](TUTORIAL.pdf) — Formatted PDF version of `TUTORIAL.md` with the rendered architecture diagram (built via `pandoc` + `xelatex` + `mmdc`).

### Engine Source Files
- [`engine_c/`](engine_c/) — Custom MicroPython C user module (`engine_core.c`, `micropython.mk`) implementing a shared-memory flat draw command buffer, input/stats buffers, fast AABB/circle collision helpers, and `Vec2` math.
- [`python/`](python/) — Allocation-light MicroPython framework (`engine.py`, `entity.py`, `input.py`) and playable verification demo (`main.py`), mounted onto MicroPython's virtual filesystem (`mp.FS`).
- [`web/`](web/) — Browser host (`index.html`, `runner.js`) that initializes `micropython.mjs`, maps keyboard/mouse state directly into WASM memory, runs the `requestAnimationFrame` loop, and batch-renders draw commands onto a 2D `<canvas>` with a live FPS/entity debug overlay.
- [`build.sh`](build.sh) & [`run.sh`](run.sh) — Automated WASM build and local HTTP server scripts.

---

## How It Works (At a Glance)

1. **One Bridge Crossing per Frame:** Instead of calling JavaScript on every rectangle or sprite, Python queues draw commands into a static 32-bit union buffer (`cmd_buf`) inside `engine_core.c`.
2. **Shared Linear Memory:** JavaScript writes keyboard/mouse state straight into `input_buf` via `Int32Array` / `Float32Array` views over `mp._module.HEAPU8.buffer`, calls `main.step(dt)` once, and batch-renders the queued commands onto `<canvas>`.
3. **GC-Friendly 60 FPS Loop:** Python classes use `__slots__`, pre-allocated entity/particle pools, and C-side collision math to avoid per-frame MicroPython garbage collection micro-stutters.

For a deeper dive into every file and build step, check out [`TUTORIAL.md`](TUTORIAL.md) or [`TUTORIAL.pdf`](TUTORIAL.pdf).

## AI assisted work
Antigravity CLI 1.5.31 (agy)
Gemini 4 Hydrogen (High)


