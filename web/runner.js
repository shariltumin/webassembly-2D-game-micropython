import { loadMicroPython } from "./micropython.mjs";

// Opcodes matching engine_c/engine_core.c
const CMD_CLEAR = 1;
const CMD_RECT = 2;
const CMD_CIRCLE = 3;
const CMD_SPRITE = 4;
const CMD_LINE = 5;
const CMD_RECT_OUTLINE = 6;

// Sprite IDs matching engine_c/engine_core.c
const SPRITE_PLAYER = 1;
const SPRITE_COIN = 2;
const SPRITE_WALL = 3;
const SPRITE_ENEMY = 4;
const SPRITE_GEM = 5;

// KeyboardEvent.code -> bit index in input_buf[0]
const KEY_MAP = new Map([
    ["KeyW", 0],
    ["KeyA", 1],
    ["KeyS", 2],
    ["KeyD", 3],
    ["ArrowUp", 4],
    ["ArrowLeft", 5],
    ["ArrowDown", 6],
    ["ArrowRight", 7],
    ["Space", 8],
    ["Enter", 9],
    ["Escape", 10],
    ["ShiftLeft", 11],
    ["ShiftRight", 11],
    ["KeyR", 12],
    ["KeyP", 13],
    ["KeyE", 14],
    ["KeyQ", 15],
]);

const PYTHON_FILES = ["input.py", "entity.py", "engine.py", "main.py"];

const canvas = document.getElementById("game-canvas");
const ctx = canvas.getContext("2d", { alpha: false });
const statusBanner = document.getElementById("status-banner");

const hudScore = document.getElementById("hud-score");
const hudWave = document.getElementById("hud-wave");
const hudLives = document.getElementById("hud-lives");
const hudFps = document.getElementById("hud-fps");
const dbgFps = document.getElementById("dbg-fps");
const dbgMs = document.getElementById("dbg-ms");
const dbgEntities = document.getElementById("dbg-entities");
const dbgCmds = document.getElementById("dbg-cmds");

// Cached CSS color strings for 0xRRGGBBAA integers
const colorCache = new Map();
function colorToCss(rgba) {
    const u = rgba >>> 0;
    let css = colorCache.get(u);
    if (css === undefined) {
        const r = (u >>> 24) & 0xff;
        const g = (u >>> 16) & 0xff;
        const b = (u >>> 8) & 0xff;
        const a = u & 0xff;
        css = a === 255
            ? `rgb(${r},${g},${b})`
            : `rgba(${r},${g},${b},${(a / 255).toFixed(3)})`;
        colorCache.set(u, css);
    }
    return css;
}

// Pre-rendered offscreen sprite cache for zero-allocation Canvas2D drawImage
function makeSpriteCanvas(size, drawFn) {
    const c = document.createElement("canvas");
    c.width = size;
    c.height = size;
    const g = c.getContext("2d");
    drawFn(g, size);
    return c;
}

function drawRoundedRect(g, x, y, w, h, r) {
    if (typeof g.roundRect === "function") {
        g.beginPath();
        g.roundRect(x, y, w, h, r);
        return;
    }
    g.beginPath();
    g.moveTo(x + r, y);
    g.lineTo(x + w - r, y);
    g.quadraticCurveTo(x + w, y, x + w, y + r);
    g.lineTo(x + w, y + h - r);
    g.quadraticCurveTo(x + w, y + h, x + w - r, y + h);
    g.lineTo(x + r, y + h);
    g.quadraticCurveTo(x, y + h, x, y + h - r);
    g.lineTo(x, y + r);
    g.quadraticCurveTo(x, y, x + r, y);
    g.closePath();
}

function buildSprites() {
    const sprites = new Map();

    // Player: sleek cyan rover with visor
    sprites.set(SPRITE_PLAYER, makeSpriteCanvas(32, (g, s) => {
        g.fillStyle = "#0284c7";
        drawRoundedRect(g, 2, 2, s - 4, s - 4, 7);
        g.fill();
        g.fillStyle = "#38bdf8";
        drawRoundedRect(g, 4, 4, s - 8, s - 10, 5);
        g.fill();
        g.fillStyle = "#e0f2fe";
        drawRoundedRect(g, 8, 8, s - 16, 7, 3);
        g.fill();
    }));

    // Coin: golden disc with shine
    sprites.set(SPRITE_COIN, makeSpriteCanvas(24, (g, s) => {
        const half = s / 2;
        g.fillStyle = "#eab308";
        g.beginPath();
        g.arc(half, half, half - 2, 0, Math.PI * 2);
        g.fill();
        g.fillStyle = "#fde047";
        g.beginPath();
        g.arc(half - 1, half - 1, half - 5, 0, Math.PI * 2);
        g.fill();
        g.fillStyle = "#fef9c3";
        g.fillRect(half - 2, 6, 4, s - 12);
    }));

    // Gem: purple diamond
    sprites.set(SPRITE_GEM, makeSpriteCanvas(24, (g, s) => {
        const half = s / 2;
        g.fillStyle = "#9333ea";
        g.beginPath();
        g.moveTo(half, 2);
        g.lineTo(s - 2, half);
        g.lineTo(half, s - 2);
        g.lineTo(2, half);
        g.closePath();
        g.fill();
        g.fillStyle = "#d8b4fe";
        g.beginPath();
        g.moveTo(half, 6);
        g.lineTo(s - 7, half);
        g.lineTo(half, half);
        g.lineTo(7, half);
        g.closePath();
        g.fill();
    }));

    // Enemy: crimson sentinel orb
    sprites.set(SPRITE_ENEMY, makeSpriteCanvas(32, (g, s) => {
        const half = s / 2;
        g.fillStyle = "#be123c";
        g.beginPath();
        g.arc(half, half, half - 2, 0, Math.PI * 2);
        g.fill();
        g.fillStyle = "#f43f5e";
        g.beginPath();
        g.arc(half, half, half - 5, 0, Math.PI * 2);
        g.fill();
        g.fillStyle = "#ffe4e6";
        g.beginPath();
        g.arc(half, half, 4, 0, Math.PI * 2);
        g.fill();
    }));

    return sprites;
}

const sprites = buildSprites();

async function fetchPythonSource(filename) {
    const candidates = [`./python/${filename}`, `../python/${filename}`];
    for (const url of candidates) {
        const resp = await fetch(url);
        if (resp.ok) {
            return await resp.text();
        }
    }
    throw new Error(`Failed to fetch Python file: ${filename}`);
}

async function mountPythonFiles(mp) {
    try {
        mp.FS.mkdir("/python");
    } catch (_) {
        // Directory may already exist
    }
    for (const file of PYTHON_FILES) {
        const src = await fetchPythonSource(file);
        mp.FS.writeFile(`/python/${file}`, src);
    }
    mp.runPython(`
import sys
if "/python" not in sys.path:
    sys.path.insert(0, "/python")
`);
}

function showError(err) {
    console.error(err);
    statusBanner.textContent = `Engine Error:\n${err.message || err}`;
    statusBanner.classList.remove("hidden");
    statusBanner.classList.add("error");
}

async function main() {
    const mp = await loadMicroPython({
        heapsize: 512 * 1024,
        stdout: (line) => console.log("[py]", line),
        stderr: (line) => console.error("[py:err]", line),
    });

    statusBanner.textContent = "Mounting Python engine files...";
    await mountPythonFiles(mp);

    const mainMod = mp.pyimport("main");
    const ptrs = mp.PyProxy.toJs(mainMod.init_game());
    const bufPtr = ptrs[0] >>> 0;
    const inputPtr = ptrs[1] >>> 0;
    const statsPtr = ptrs[2] >>> 0;
    const stepFn = mainMod.step;

    let cachedBuffer = null;
    let heapF32 = null;
    let heapI32 = null;

    function syncHeaps() {
        const buf = mp._module.HEAPU8.buffer;
        if (buf !== cachedBuffer) {
            cachedBuffer = buf;
            heapF32 = new Float32Array(buf);
            heapI32 = new Int32Array(buf);
        }
    }

    // Input state tracked on JS side and written once per frame to WASM memory
    let keysDown0 = 0;
    let mouseX = 0;
    let mouseY = 0;
    let mouseButtons = 0;

    function updateMousePos(e) {
        const rect = canvas.getBoundingClientRect();
        mouseX = ((e.clientX - rect.left) / rect.width) * canvas.width;
        mouseY = ((e.clientY - rect.top) / rect.height) * canvas.height;
    }

    window.addEventListener("keydown", (e) => {
        const bit = KEY_MAP.get(e.code);
        if (bit !== undefined) {
            keysDown0 |= 1 << bit;
            if (e.code === "Space" || e.code.startsWith("Arrow")) {
                e.preventDefault();
            }
        }
    });

    window.addEventListener("keyup", (e) => {
        const bit = KEY_MAP.get(e.code);
        if (bit !== undefined) {
            keysDown0 &= ~(1 << bit);
        }
    });

    window.addEventListener("blur", () => {
        keysDown0 = 0;
        mouseButtons = 0;
    });

    canvas.addEventListener("mousemove", updateMousePos);
    canvas.addEventListener("mousedown", (e) => {
        updateMousePos(e);
        mouseButtons = e.buttons;
    });
    window.addEventListener("mouseup", (e) => {
        mouseButtons = e.buttons;
    });

    function renderCommands(wordCount) {
        const base = bufPtr >> 2;
        const end = base + wordCount;
        let i = base;

        while (i < end) {
            const op = heapI32[i];
            switch (op) {
                case CMD_CLEAR: {
                    ctx.fillStyle = colorToCss(heapI32[i + 1]);
                    ctx.fillRect(0, 0, canvas.width, canvas.height);
                    i += 2;
                    break;
                }
                case CMD_RECT: {
                    ctx.fillStyle = colorToCss(heapI32[i + 1]);
                    ctx.fillRect(
                        heapF32[i + 2],
                        heapF32[i + 3],
                        heapF32[i + 4],
                        heapF32[i + 5],
                    );
                    i += 6;
                    break;
                }
                case CMD_RECT_OUTLINE: {
                    ctx.strokeStyle = colorToCss(heapI32[i + 1]);
                    ctx.lineWidth = heapF32[i + 6];
                    ctx.strokeRect(
                        heapF32[i + 2],
                        heapF32[i + 3],
                        heapF32[i + 4],
                        heapF32[i + 5],
                    );
                    i += 7;
                    break;
                }
                case CMD_CIRCLE: {
                    const r = heapF32[i + 4];
                    if (r > 0) {
                        ctx.fillStyle = colorToCss(heapI32[i + 1]);
                        ctx.beginPath();
                        ctx.arc(heapF32[i + 2], heapF32[i + 3], r, 0, Math.PI * 2);
                        ctx.fill();
                    }
                    i += 5;
                    break;
                }
                case CMD_SPRITE: {
                    const spriteId = heapI32[i + 1];
                    const x = heapF32[i + 2];
                    const y = heapF32[i + 3];
                    const w = heapF32[i + 4];
                    const h = heapF32[i + 5];
                    const tint = heapI32[i + 6];
                    const img = sprites.get(spriteId);
                    if (img) {
                        ctx.drawImage(img, x, y, w, h);
                        if (spriteId === SPRITE_PLAYER && (tint >>> 0) === 0x7dd3fcff) {
                            ctx.strokeStyle = "#e0f2fe";
                            ctx.lineWidth = 2;
                            ctx.strokeRect(x - 2, y - 2, w + 4, h + 4);
                        }
                    } else {
                        ctx.fillStyle = colorToCss(tint);
                        ctx.fillRect(x, y, w, h);
                    }
                    i += 7;
                    break;
                }
                case CMD_LINE: {
                    ctx.strokeStyle = colorToCss(heapI32[i + 1]);
                    ctx.lineWidth = heapF32[i + 6];
                    ctx.beginPath();
                    ctx.moveTo(heapF32[i + 2], heapF32[i + 3]);
                    ctx.lineTo(heapF32[i + 4], heapF32[i + 5]);
                    ctx.stroke();
                    i += 7;
                    break;
                }
                default: {
                    console.warn("Unknown draw command opcode:", op);
                    return;
                }
            }
        }
    }

    let lastTime = performance.now();
    let fpsSmooth = 60;
    let overlayTimer = 0;

    statusBanner.classList.add("hidden");

    function frame(now) {
        try {
            const rawDt = (now - lastTime) * 0.001;
            lastTime = now;
            const dt = rawDt > 0.05 ? 0.05 : (rawDt < 0.0001 ? 0.016 : rawDt);

            syncHeaps();

            // Write input state directly to WASM memory
            const inBase = inputPtr >> 2;
            heapI32[inBase + 0] = keysDown0;
            heapI32[inBase + 1] = 0;
            heapF32[inBase + 2] = mouseX;
            heapF32[inBase + 3] = mouseY;
            heapI32[inBase + 4] = mouseButtons;
            heapI32[inBase + 5] = canvas.width;
            heapI32[inBase + 6] = canvas.height;

            const t0 = performance.now();
            const wordCount = stepFn(dt);
            syncHeaps();

            renderCommands(wordCount);
            const frameMs = performance.now() - t0;

            // Read stats directly from WASM memory
            const stBase = statsPtr >> 2;
            const activeEntities = heapI32[stBase + 0];
            const score = heapI32[stBase + 1];
            const lives = heapI32[stBase + 2];
            const wave = heapI32[stBase + 3];

            if (lives <= 0) {
                ctx.fillStyle = "#f8fafc";
                ctx.font = "bold 20px ui-monospace, monospace";
                ctx.textAlign = "center";
                ctx.fillText("GAME OVER — Press R to Restart", canvas.width / 2, canvas.height / 2 + 6);
            }

            const instFps = rawDt > 0 ? 1.0 / rawDt : 60.0;
            fpsSmooth = fpsSmooth * 0.9 + instFps * 0.1;

            overlayTimer += dt;
            if (overlayTimer >= 0.1) {
                overlayTimer = 0;
                const fpsRounded = Math.round(fpsSmooth);
                hudFps.textContent = fpsRounded;
                hudScore.textContent = score;
                hudWave.textContent = wave;
                hudLives.textContent = lives;
                dbgFps.textContent = fpsRounded;
                dbgMs.textContent = frameMs.toFixed(2);
                dbgEntities.textContent = activeEntities;
                dbgCmds.textContent = wordCount;
            }

            requestAnimationFrame(frame);
        } catch (err) {
            showError(err);
        }
    }

    requestAnimationFrame(frame);
}

main().catch(showError);
