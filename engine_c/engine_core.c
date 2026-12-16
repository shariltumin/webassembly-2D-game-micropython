/*
 * engine_core.c - High-performance MicroPython C user module for MP-WASM 2D engine.
 *
 * Provides:
 *  - Flat 32-bit union draw command buffer (read directly by JS via HEAPF32/HEAP32)
 *  - Shared input & stats buffers (written/read directly by JS with zero bridge overhead)
 *  - Fast AABB / circle collision detection and vector math helpers + Vec2 type
 */

#include <math.h>
#include <stdbool.h>
#include <stdint.h>

#include "py/obj.h"
#include "py/runtime.h"

// ---------------------------------------------------------------------------
// Draw command buffer
// ---------------------------------------------------------------------------

#define CMD_BUF_CAP 32768

enum {
    CMD_CLEAR = 1,
    CMD_RECT = 2,
    CMD_CIRCLE = 3,
    CMD_SPRITE = 4,
    CMD_LINE = 5,
    CMD_RECT_OUTLINE = 6,
};

enum {
    SPRITE_PLAYER = 1,
    SPRITE_COIN = 2,
    SPRITE_WALL = 3,
    SPRITE_ENEMY = 4,
    SPRITE_GEM = 5,
};

typedef union {
    int32_t i;
    uint32_t u;
    float f;
} engine_word_t;

static engine_word_t cmd_buf[CMD_BUF_CAP];
static int32_t cmd_len = 0;
static int32_t cmd_dropped = 0;

// ---------------------------------------------------------------------------
// Shared input & stats buffers
// ---------------------------------------------------------------------------
// Input layout (7 x 32-bit words):
//   [0] int32  keys_down_0 (bits 0..31)
//   [1] int32  keys_down_1 (bits 32..63)
//   [2] float  mouse_x
//   [3] float  mouse_y
//   [4] int32  mouse_buttons (bit 0=L, 1=M, 2=R)
//   [5] int32  screen_width
//   [6] int32  screen_height

#define INPUT_BUF_WORDS 7
static engine_word_t input_buf[INPUT_BUF_WORDS];
static uint32_t prev_keys_0 = 0;
static uint32_t prev_keys_1 = 0;
static uint32_t prev_mouse_buttons = 0;

// Stats layout (4 x 32-bit words, read by JS overlay):
//   [0] int32  active_entities
//   [1] int32  score
//   [2] int32  lives
//   [3] int32  wave
#define STATS_BUF_WORDS 4
static int32_t stats_buf[STATS_BUF_WORDS];

enum {
    KEY_W = 0,
    KEY_A = 1,
    KEY_S = 2,
    KEY_D = 3,
    KEY_UP = 4,
    KEY_LEFT = 5,
    KEY_DOWN = 6,
    KEY_RIGHT = 7,
    KEY_SPACE = 8,
    KEY_ENTER = 9,
    KEY_ESC = 10,
    KEY_SHIFT = 11,
    KEY_R = 12,
    KEY_P = 13,
    KEY_E = 14,
    KEY_Q = 15,
};

enum {
    MOUSE_LEFT = 1,
    MOUSE_MIDDLE = 2,
    MOUSE_RIGHT = 4,
};

static inline bool cmd_reserve(int32_t words) {
    if (cmd_len + words > CMD_BUF_CAP) {
        cmd_dropped++;
        return false;
    }
    return true;
}

static mp_obj_t engine_clear_cmds(void) {
    cmd_len = 0;
    cmd_dropped = 0;
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_0(engine_clear_cmds_obj, engine_clear_cmds);

static mp_obj_t engine_cmd_clear(mp_obj_t rgba_obj) {
    if (cmd_reserve(2)) {
        cmd_buf[cmd_len++].i = CMD_CLEAR;
        cmd_buf[cmd_len++].u = (uint32_t)mp_obj_get_int_truncated(rgba_obj);
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(engine_cmd_clear_obj, engine_cmd_clear);

static mp_obj_t engine_cmd_rect(size_t n_args, const mp_obj_t *args) {
    (void)n_args;
    if (cmd_reserve(6)) {
        cmd_buf[cmd_len++].i = CMD_RECT;
        cmd_buf[cmd_len++].u = (uint32_t)mp_obj_get_int_truncated(args[4]);
        cmd_buf[cmd_len++].f = (float)mp_obj_get_float(args[0]);
        cmd_buf[cmd_len++].f = (float)mp_obj_get_float(args[1]);
        cmd_buf[cmd_len++].f = (float)mp_obj_get_float(args[2]);
        cmd_buf[cmd_len++].f = (float)mp_obj_get_float(args[3]);
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(engine_cmd_rect_obj, 5, 5, engine_cmd_rect);

static mp_obj_t engine_cmd_rect_outline(size_t n_args, const mp_obj_t *args) {
    float lw = (n_args >= 6) ? (float)mp_obj_get_float(args[5]) : 1.0f;
    if (cmd_reserve(7)) {
        cmd_buf[cmd_len++].i = CMD_RECT_OUTLINE;
        cmd_buf[cmd_len++].u = (uint32_t)mp_obj_get_int_truncated(args[4]);
        cmd_buf[cmd_len++].f = (float)mp_obj_get_float(args[0]);
        cmd_buf[cmd_len++].f = (float)mp_obj_get_float(args[1]);
        cmd_buf[cmd_len++].f = (float)mp_obj_get_float(args[2]);
        cmd_buf[cmd_len++].f = (float)mp_obj_get_float(args[3]);
        cmd_buf[cmd_len++].f = lw;
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(engine_cmd_rect_outline_obj, 5, 6, engine_cmd_rect_outline);

static mp_obj_t engine_cmd_circle(size_t n_args, const mp_obj_t *args) {
    (void)n_args;
    if (cmd_reserve(5)) {
        cmd_buf[cmd_len++].i = CMD_CIRCLE;
        cmd_buf[cmd_len++].u = (uint32_t)mp_obj_get_int_truncated(args[3]);
        cmd_buf[cmd_len++].f = (float)mp_obj_get_float(args[0]);
        cmd_buf[cmd_len++].f = (float)mp_obj_get_float(args[1]);
        cmd_buf[cmd_len++].f = (float)mp_obj_get_float(args[2]);
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(engine_cmd_circle_obj, 4, 4, engine_cmd_circle);

static mp_obj_t engine_cmd_sprite(size_t n_args, const mp_obj_t *args) {
    uint32_t tint = (n_args >= 6) ? (uint32_t)mp_obj_get_int_truncated(args[5]) : 0xFFFFFFFFu;
    if (cmd_reserve(7)) {
        cmd_buf[cmd_len++].i = CMD_SPRITE;
        cmd_buf[cmd_len++].i = (int32_t)mp_obj_get_int(args[0]);
        cmd_buf[cmd_len++].f = (float)mp_obj_get_float(args[1]);
        cmd_buf[cmd_len++].f = (float)mp_obj_get_float(args[2]);
        cmd_buf[cmd_len++].f = (float)mp_obj_get_float(args[3]);
        cmd_buf[cmd_len++].f = (float)mp_obj_get_float(args[4]);
        cmd_buf[cmd_len++].u = tint;
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(engine_cmd_sprite_obj, 5, 6, engine_cmd_sprite);

static mp_obj_t engine_cmd_line(size_t n_args, const mp_obj_t *args) {
    float width = (n_args >= 6) ? (float)mp_obj_get_float(args[5]) : 1.0f;
    if (cmd_reserve(7)) {
        cmd_buf[cmd_len++].i = CMD_LINE;
        cmd_buf[cmd_len++].u = (uint32_t)mp_obj_get_int_truncated(args[4]);
        cmd_buf[cmd_len++].f = (float)mp_obj_get_float(args[0]);
        cmd_buf[cmd_len++].f = (float)mp_obj_get_float(args[1]);
        cmd_buf[cmd_len++].f = (float)mp_obj_get_float(args[2]);
        cmd_buf[cmd_len++].f = (float)mp_obj_get_float(args[3]);
        cmd_buf[cmd_len++].f = width;
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(engine_cmd_line_obj, 5, 6, engine_cmd_line);

static mp_obj_t engine_get_buf_ptr(void) {
    return mp_obj_new_int_from_uint((mp_uint_t)(uintptr_t)cmd_buf);
}
static MP_DEFINE_CONST_FUN_OBJ_0(engine_get_buf_ptr_obj, engine_get_buf_ptr);

static mp_obj_t engine_get_buf_len(void) {
    return mp_obj_new_int(cmd_len);
}
static MP_DEFINE_CONST_FUN_OBJ_0(engine_get_buf_len_obj, engine_get_buf_len);

static mp_obj_t engine_get_buf_cap(void) {
    return mp_obj_new_int(CMD_BUF_CAP);
}
static MP_DEFINE_CONST_FUN_OBJ_0(engine_get_buf_cap_obj, engine_get_buf_cap);

static mp_obj_t engine_get_dropped_cmds(void) {
    return mp_obj_new_int(cmd_dropped);
}
static MP_DEFINE_CONST_FUN_OBJ_0(engine_get_dropped_cmds_obj, engine_get_dropped_cmds);

// ---------------------------------------------------------------------------
// Input & stats buffer bindings
// ---------------------------------------------------------------------------

static mp_obj_t engine_get_input_ptr(void) {
    return mp_obj_new_int_from_uint((mp_uint_t)(uintptr_t)input_buf);
}
static MP_DEFINE_CONST_FUN_OBJ_0(engine_get_input_ptr_obj, engine_get_input_ptr);

static mp_obj_t engine_get_stats_ptr(void) {
    return mp_obj_new_int_from_uint((mp_uint_t)(uintptr_t)stats_buf);
}
static MP_DEFINE_CONST_FUN_OBJ_0(engine_get_stats_ptr_obj, engine_get_stats_ptr);

static mp_obj_t engine_set_stats(size_t n_args, const mp_obj_t *args) {
    stats_buf[0] = (int32_t)mp_obj_get_int(args[0]);
    if (n_args >= 2) {
        stats_buf[1] = (int32_t)mp_obj_get_int(args[1]);
    }
    if (n_args >= 3) {
        stats_buf[2] = (int32_t)mp_obj_get_int(args[2]);
    }
    if (n_args >= 4) {
        stats_buf[3] = (int32_t)mp_obj_get_int(args[3]);
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(engine_set_stats_obj, 1, 4, engine_set_stats);

static mp_obj_t engine_input_end_frame(void) {
    prev_keys_0 = input_buf[0].u;
    prev_keys_1 = input_buf[1].u;
    prev_mouse_buttons = input_buf[4].u;
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_0(engine_input_end_frame_obj, engine_input_end_frame);

static inline bool read_key_bit(uint32_t w0, uint32_t w1, int key) {
    if (key < 0 || key >= 64) {
        return false;
    }
    if (key < 32) {
        return ((w0 >> (uint32_t)key) & 1u) != 0;
    }
    return ((w1 >> (uint32_t)(key - 32)) & 1u) != 0;
}

static mp_obj_t engine_key_down(mp_obj_t key_obj) {
    int key = (int)mp_obj_get_int(key_obj);
    return mp_obj_new_bool(read_key_bit(input_buf[0].u, input_buf[1].u, key));
}
static MP_DEFINE_CONST_FUN_OBJ_1(engine_key_down_obj, engine_key_down);

static mp_obj_t engine_key_pressed(mp_obj_t key_obj) {
    int key = (int)mp_obj_get_int(key_obj);
    uint32_t d0 = input_buf[0].u & ~prev_keys_0;
    uint32_t d1 = input_buf[1].u & ~prev_keys_1;
    return mp_obj_new_bool(read_key_bit(d0, d1, key));
}
static MP_DEFINE_CONST_FUN_OBJ_1(engine_key_pressed_obj, engine_key_pressed);

static mp_obj_t engine_key_released(mp_obj_t key_obj) {
    int key = (int)mp_obj_get_int(key_obj);
    uint32_t d0 = ~input_buf[0].u & prev_keys_0;
    uint32_t d1 = ~input_buf[1].u & prev_keys_1;
    return mp_obj_new_bool(read_key_bit(d0, d1, key));
}
static MP_DEFINE_CONST_FUN_OBJ_1(engine_key_released_obj, engine_key_released);

static mp_obj_t engine_mouse_x(void) {
    return mp_obj_new_float((mp_float_t)input_buf[2].f);
}
static MP_DEFINE_CONST_FUN_OBJ_0(engine_mouse_x_obj, engine_mouse_x);

static mp_obj_t engine_mouse_y(void) {
    return mp_obj_new_float((mp_float_t)input_buf[3].f);
}
static MP_DEFINE_CONST_FUN_OBJ_0(engine_mouse_y_obj, engine_mouse_y);

static mp_obj_t engine_mouse_buttons(void) {
    return mp_obj_new_int(input_buf[4].i);
}
static MP_DEFINE_CONST_FUN_OBJ_0(engine_mouse_buttons_obj, engine_mouse_buttons);

static mp_obj_t engine_mouse_down(mp_obj_t btn_obj) {
    uint32_t mask = (uint32_t)mp_obj_get_int_truncated(btn_obj);
    return mp_obj_new_bool((input_buf[4].u & mask) != 0);
}
static MP_DEFINE_CONST_FUN_OBJ_1(engine_mouse_down_obj, engine_mouse_down);

static mp_obj_t engine_mouse_pressed(mp_obj_t btn_obj) {
    uint32_t mask = (uint32_t)mp_obj_get_int_truncated(btn_obj);
    return mp_obj_new_bool(((input_buf[4].u & ~prev_mouse_buttons) & mask) != 0);
}
static MP_DEFINE_CONST_FUN_OBJ_1(engine_mouse_pressed_obj, engine_mouse_pressed);

static mp_obj_t engine_screen_width(void) {
    return mp_obj_new_int(input_buf[5].i);
}
static MP_DEFINE_CONST_FUN_OBJ_0(engine_screen_width_obj, engine_screen_width);

static mp_obj_t engine_screen_height(void) {
    return mp_obj_new_int(input_buf[6].i);
}
static MP_DEFINE_CONST_FUN_OBJ_0(engine_screen_height_obj, engine_screen_height);

static mp_obj_t engine_set_key_state(mp_obj_t key_obj, mp_obj_t down_obj) {
    int key = (int)mp_obj_get_int(key_obj);
    bool down = mp_obj_is_true(down_obj);
    if (key >= 0 && key < 32) {
        if (down) {
            input_buf[0].u |= (1u << (uint32_t)key);
        } else {
            input_buf[0].u &= ~(1u << (uint32_t)key);
        }
    } else if (key >= 32 && key < 64) {
        if (down) {
            input_buf[1].u |= (1u << (uint32_t)(key - 32));
        } else {
            input_buf[1].u &= ~(1u << (uint32_t)(key - 32));
        }
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_2(engine_set_key_state_obj, engine_set_key_state);

static mp_obj_t engine_set_mouse_state(mp_obj_t x_obj, mp_obj_t y_obj, mp_obj_t btn_obj) {
    input_buf[2].f = (float)mp_obj_get_float(x_obj);
    input_buf[3].f = (float)mp_obj_get_float(y_obj);
    input_buf[4].i = (int32_t)mp_obj_get_int(btn_obj);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_3(engine_set_mouse_state_obj, engine_set_mouse_state);

static mp_obj_t engine_set_screen_size(mp_obj_t w_obj, mp_obj_t h_obj) {
    input_buf[5].i = (int32_t)mp_obj_get_int(w_obj);
    input_buf[6].i = (int32_t)mp_obj_get_int(h_obj);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_2(engine_set_screen_size_obj, engine_set_screen_size);

// ---------------------------------------------------------------------------
// Fast C collision detection
// ---------------------------------------------------------------------------

static mp_obj_t engine_aabb_overlap(size_t n_args, const mp_obj_t *args) {
    (void)n_args;
    float x1 = (float)mp_obj_get_float(args[0]);
    float y1 = (float)mp_obj_get_float(args[1]);
    float w1 = (float)mp_obj_get_float(args[2]);
    float h1 = (float)mp_obj_get_float(args[3]);
    float x2 = (float)mp_obj_get_float(args[4]);
    float y2 = (float)mp_obj_get_float(args[5]);
    float w2 = (float)mp_obj_get_float(args[6]);
    float h2 = (float)mp_obj_get_float(args[7]);

    bool hit = (x1 < x2 + w2) && (x1 + w1 > x2) &&
        (y1 < y2 + h2) && (y1 + h1 > y2);
    return mp_obj_new_bool(hit);
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(engine_aabb_overlap_obj, 8, 8, engine_aabb_overlap);

// Returns None if no overlap, or (dx, dy) minimum translation vector to push rect1 out of rect2.
static mp_obj_t engine_aabb_resolve(size_t n_args, const mp_obj_t *args) {
    (void)n_args;
    float x1 = (float)mp_obj_get_float(args[0]);
    float y1 = (float)mp_obj_get_float(args[1]);
    float w1 = (float)mp_obj_get_float(args[2]);
    float h1 = (float)mp_obj_get_float(args[3]);
    float x2 = (float)mp_obj_get_float(args[4]);
    float y2 = (float)mp_obj_get_float(args[5]);
    float w2 = (float)mp_obj_get_float(args[6]);
    float h2 = (float)mp_obj_get_float(args[7]);

    float r1 = x1 + w1;
    float b1 = y1 + h1;
    float r2 = x2 + w2;
    float b2 = y2 + h2;

    if (x1 >= r2 || r1 <= x2 || y1 >= b2 || b1 <= y2) {
        return mp_const_none;
    }

    float ox = (r1 < r2 ? r1 : r2) - (x1 > x2 ? x1 : x2);
    float oy = (b1 < b2 ? b1 : b2) - (y1 > y2 ? y1 : y2);

    float px = 0.0f;
    float py = 0.0f;
    if (ox < oy) {
        float cx1 = x1 + w1 * 0.5f;
        float cx2 = x2 + w2 * 0.5f;
        px = (cx1 < cx2) ? -ox : ox;
    } else {
        float cy1 = y1 + h1 * 0.5f;
        float cy2 = y2 + h2 * 0.5f;
        py = (cy1 < cy2) ? -oy : oy;
    }

    mp_obj_t tuple[2] = {
        mp_obj_new_float((mp_float_t)px),
        mp_obj_new_float((mp_float_t)py),
    };
    return mp_obj_new_tuple(2, tuple);
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(engine_aabb_resolve_obj, 8, 8, engine_aabb_resolve);

static mp_obj_t engine_circle_overlap(size_t n_args, const mp_obj_t *args) {
    (void)n_args;
    float x1 = (float)mp_obj_get_float(args[0]);
    float y1 = (float)mp_obj_get_float(args[1]);
    float r1 = (float)mp_obj_get_float(args[2]);
    float x2 = (float)mp_obj_get_float(args[3]);
    float y2 = (float)mp_obj_get_float(args[4]);
    float r2 = (float)mp_obj_get_float(args[5]);

    float dx = x2 - x1;
    float dy = y2 - y1;
    float rsum = r1 + r2;
    return mp_obj_new_bool((dx * dx + dy * dy) <= (rsum * rsum));
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(engine_circle_overlap_obj, 6, 6, engine_circle_overlap);

static mp_obj_t engine_circle_aabb_overlap(size_t n_args, const mp_obj_t *args) {
    (void)n_args;
    float cx = (float)mp_obj_get_float(args[0]);
    float cy = (float)mp_obj_get_float(args[1]);
    float r = (float)mp_obj_get_float(args[2]);
    float rx = (float)mp_obj_get_float(args[3]);
    float ry = (float)mp_obj_get_float(args[4]);
    float rw = (float)mp_obj_get_float(args[5]);
    float rh = (float)mp_obj_get_float(args[6]);

    float nx = cx < rx ? rx : (cx > rx + rw ? rx + rw : cx);
    float ny = cy < ry ? ry : (cy > ry + rh ? ry + rh : cy);
    float dx = cx - nx;
    float dy = cy - ny;
    return mp_obj_new_bool((dx * dx + dy * dy) <= (r * r));
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(engine_circle_aabb_overlap_obj, 7, 7, engine_circle_aabb_overlap);

static mp_obj_t engine_point_in_rect(size_t n_args, const mp_obj_t *args) {
    (void)n_args;
    float px = (float)mp_obj_get_float(args[0]);
    float py = (float)mp_obj_get_float(args[1]);
    float rx = (float)mp_obj_get_float(args[2]);
    float ry = (float)mp_obj_get_float(args[3]);
    float rw = (float)mp_obj_get_float(args[4]);
    float rh = (float)mp_obj_get_float(args[5]);

    return mp_obj_new_bool(px >= rx && px <= rx + rw && py >= ry && py <= ry + rh);
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(engine_point_in_rect_obj, 6, 6, engine_point_in_rect);

// ---------------------------------------------------------------------------
// Vector & scalar math helpers
// ---------------------------------------------------------------------------

static mp_obj_t engine_vec_len(mp_obj_t x_obj, mp_obj_t y_obj) {
    float x = (float)mp_obj_get_float(x_obj);
    float y = (float)mp_obj_get_float(y_obj);
    return mp_obj_new_float((mp_float_t)sqrtf(x * x + y * y));
}
static MP_DEFINE_CONST_FUN_OBJ_2(engine_vec_len_obj, engine_vec_len);

static mp_obj_t engine_vec_len_sq(mp_obj_t x_obj, mp_obj_t y_obj) {
    float x = (float)mp_obj_get_float(x_obj);
    float y = (float)mp_obj_get_float(y_obj);
    return mp_obj_new_float((mp_float_t)(x * x + y * y));
}
static MP_DEFINE_CONST_FUN_OBJ_2(engine_vec_len_sq_obj, engine_vec_len_sq);

static mp_obj_t engine_vec_dist(size_t n_args, const mp_obj_t *args) {
    (void)n_args;
    float dx = (float)mp_obj_get_float(args[2]) - (float)mp_obj_get_float(args[0]);
    float dy = (float)mp_obj_get_float(args[3]) - (float)mp_obj_get_float(args[1]);
    return mp_obj_new_float((mp_float_t)sqrtf(dx * dx + dy * dy));
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(engine_vec_dist_obj, 4, 4, engine_vec_dist);

static mp_obj_t engine_vec_dist_sq(size_t n_args, const mp_obj_t *args) {
    (void)n_args;
    float dx = (float)mp_obj_get_float(args[2]) - (float)mp_obj_get_float(args[0]);
    float dy = (float)mp_obj_get_float(args[3]) - (float)mp_obj_get_float(args[1]);
    return mp_obj_new_float((mp_float_t)(dx * dx + dy * dy));
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(engine_vec_dist_sq_obj, 4, 4, engine_vec_dist_sq);

static mp_obj_t engine_vec_dot(size_t n_args, const mp_obj_t *args) {
    (void)n_args;
    float x1 = (float)mp_obj_get_float(args[0]);
    float y1 = (float)mp_obj_get_float(args[1]);
    float x2 = (float)mp_obj_get_float(args[2]);
    float y2 = (float)mp_obj_get_float(args[3]);
    return mp_obj_new_float((mp_float_t)(x1 * x2 + y1 * y2));
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(engine_vec_dot_obj, 4, 4, engine_vec_dot);

static mp_obj_t engine_lerp(mp_obj_t a_obj, mp_obj_t b_obj, mp_obj_t t_obj) {
    float a = (float)mp_obj_get_float(a_obj);
    float b = (float)mp_obj_get_float(b_obj);
    float t = (float)mp_obj_get_float(t_obj);
    return mp_obj_new_float((mp_float_t)(a + (b - a) * t));
}
static MP_DEFINE_CONST_FUN_OBJ_3(engine_lerp_obj, engine_lerp);

static mp_obj_t engine_clamp(mp_obj_t v_obj, mp_obj_t lo_obj, mp_obj_t hi_obj) {
    float v = (float)mp_obj_get_float(v_obj);
    float lo = (float)mp_obj_get_float(lo_obj);
    float hi = (float)mp_obj_get_float(hi_obj);
    if (v < lo) {
        v = lo;
    } else if (v > hi) {
        v = hi;
    }
    return mp_obj_new_float((mp_float_t)v);
}
static MP_DEFINE_CONST_FUN_OBJ_3(engine_clamp_obj, engine_clamp);

static mp_obj_t engine_rgba(size_t n_args, const mp_obj_t *args) {
    uint32_t r = (uint32_t)(mp_obj_get_int(args[0]) & 0xFF);
    uint32_t g = (uint32_t)(mp_obj_get_int(args[1]) & 0xFF);
    uint32_t b = (uint32_t)(mp_obj_get_int(args[2]) & 0xFF);
    uint32_t a = (n_args >= 4) ? (uint32_t)(mp_obj_get_int(args[3]) & 0xFF) : 255u;
    uint32_t packed = (r << 24) | (g << 16) | (b << 8) | a;
    return mp_obj_new_int_from_uint(packed);
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(engine_rgba_obj, 3, 4, engine_rgba);

// ---------------------------------------------------------------------------
// C-backed mutable Vec2 (zero GC allocation during in-place math)
// ---------------------------------------------------------------------------

typedef struct _engine_vec2_t {
    mp_obj_base_t base;
    float x;
    float y;
} engine_vec2_t;

static mp_obj_t vec2_make_new(const mp_obj_type_t *type, size_t n_args, size_t n_kw, const mp_obj_t *args) {
    mp_arg_check_num(n_args, n_kw, 0, 2, false);
    engine_vec2_t *self = mp_obj_malloc(engine_vec2_t, type);
    self->x = (n_args >= 1) ? (float)mp_obj_get_float(args[0]) : 0.0f;
    self->y = (n_args >= 2) ? (float)mp_obj_get_float(args[1]) : 0.0f;
    return MP_OBJ_FROM_PTR(self);
}

static void vec2_attr(mp_obj_t self_in, qstr attr, mp_obj_t *dest) {
    engine_vec2_t *self = MP_OBJ_TO_PTR(self_in);
    if (attr != MP_QSTR_x && attr != MP_QSTR_y) {
        dest[1] = MP_OBJ_SENTINEL;
        return;
    }
    if (dest[0] == MP_OBJ_NULL) {
        float val = (attr == MP_QSTR_x) ? self->x : self->y;
        dest[0] = mp_obj_new_float((mp_float_t)val);
    } else if (dest[0] == MP_OBJ_SENTINEL) {
        if (dest[1] == MP_OBJ_NULL) {
            return;
        }
        float val = (float)mp_obj_get_float(dest[1]);
        if (attr == MP_QSTR_x) {
            self->x = val;
        } else {
            self->y = val;
        }
        dest[0] = MP_OBJ_NULL;
    }
}

static mp_obj_t vec2_set(mp_obj_t self_in, mp_obj_t x_obj, mp_obj_t y_obj) {
    engine_vec2_t *self = MP_OBJ_TO_PTR(self_in);
    self->x = (float)mp_obj_get_float(x_obj);
    self->y = (float)mp_obj_get_float(y_obj);
    return self_in;
}
static MP_DEFINE_CONST_FUN_OBJ_3(vec2_set_obj, vec2_set);

static mp_obj_t vec2_add(mp_obj_t self_in, mp_obj_t dx_obj, mp_obj_t dy_obj) {
    engine_vec2_t *self = MP_OBJ_TO_PTR(self_in);
    self->x += (float)mp_obj_get_float(dx_obj);
    self->y += (float)mp_obj_get_float(dy_obj);
    return self_in;
}
static MP_DEFINE_CONST_FUN_OBJ_3(vec2_add_obj, vec2_add);

static mp_obj_t vec2_scale(mp_obj_t self_in, mp_obj_t s_obj) {
    engine_vec2_t *self = MP_OBJ_TO_PTR(self_in);
    float s = (float)mp_obj_get_float(s_obj);
    self->x *= s;
    self->y *= s;
    return self_in;
}
static MP_DEFINE_CONST_FUN_OBJ_2(vec2_scale_obj, vec2_scale);

static mp_obj_t vec2_normalize(mp_obj_t self_in) {
    engine_vec2_t *self = MP_OBJ_TO_PTR(self_in);
    float len_sq = self->x * self->x + self->y * self->y;
    if (len_sq > 1e-12f) {
        float inv = 1.0f / sqrtf(len_sq);
        self->x *= inv;
        self->y *= inv;
    }
    return self_in;
}
static MP_DEFINE_CONST_FUN_OBJ_1(vec2_normalize_obj, vec2_normalize);

static mp_obj_t vec2_length(mp_obj_t self_in) {
    engine_vec2_t *self = MP_OBJ_TO_PTR(self_in);
    return mp_obj_new_float((mp_float_t)sqrtf(self->x * self->x + self->y * self->y));
}
static MP_DEFINE_CONST_FUN_OBJ_1(vec2_length_obj, vec2_length);

static const mp_rom_map_elem_t vec2_locals_dict_table[] = {
    { MP_ROM_QSTR(MP_QSTR_set), MP_ROM_PTR(&vec2_set_obj) },
    { MP_ROM_QSTR(MP_QSTR_add), MP_ROM_PTR(&vec2_add_obj) },
    { MP_ROM_QSTR(MP_QSTR_scale), MP_ROM_PTR(&vec2_scale_obj) },
    { MP_ROM_QSTR(MP_QSTR_normalize), MP_ROM_PTR(&vec2_normalize_obj) },
    { MP_ROM_QSTR(MP_QSTR_length), MP_ROM_PTR(&vec2_length_obj) },
};
static MP_DEFINE_CONST_DICT(vec2_locals_dict, vec2_locals_dict_table);

static MP_DEFINE_CONST_OBJ_TYPE(
    engine_type_vec2,
    MP_QSTR_Vec2,
    MP_TYPE_FLAG_NONE,
    make_new, vec2_make_new,
    attr, vec2_attr,
    locals_dict, &vec2_locals_dict
    );

// ---------------------------------------------------------------------------
// Module registration
// ---------------------------------------------------------------------------

static const mp_rom_map_elem_t engine_core_globals_table[] = {
    { MP_ROM_QSTR(MP_QSTR___name__), MP_ROM_QSTR(MP_QSTR_engine_core) },

    // Command constants
    { MP_ROM_QSTR(MP_QSTR_CMD_CLEAR), MP_ROM_INT(CMD_CLEAR) },
    { MP_ROM_QSTR(MP_QSTR_CMD_RECT), MP_ROM_INT(CMD_RECT) },
    { MP_ROM_QSTR(MP_QSTR_CMD_CIRCLE), MP_ROM_INT(CMD_CIRCLE) },
    { MP_ROM_QSTR(MP_QSTR_CMD_SPRITE), MP_ROM_INT(CMD_SPRITE) },
    { MP_ROM_QSTR(MP_QSTR_CMD_LINE), MP_ROM_INT(CMD_LINE) },
    { MP_ROM_QSTR(MP_QSTR_CMD_RECT_OUTLINE), MP_ROM_INT(CMD_RECT_OUTLINE) },

    // Sprite IDs
    { MP_ROM_QSTR(MP_QSTR_SPRITE_PLAYER), MP_ROM_INT(SPRITE_PLAYER) },
    { MP_ROM_QSTR(MP_QSTR_SPRITE_COIN), MP_ROM_INT(SPRITE_COIN) },
    { MP_ROM_QSTR(MP_QSTR_SPRITE_WALL), MP_ROM_INT(SPRITE_WALL) },
    { MP_ROM_QSTR(MP_QSTR_SPRITE_ENEMY), MP_ROM_INT(SPRITE_ENEMY) },
    { MP_ROM_QSTR(MP_QSTR_SPRITE_GEM), MP_ROM_INT(SPRITE_GEM) },

    // Key indices
    { MP_ROM_QSTR(MP_QSTR_KEY_W), MP_ROM_INT(KEY_W) },
    { MP_ROM_QSTR(MP_QSTR_KEY_A), MP_ROM_INT(KEY_A) },
    { MP_ROM_QSTR(MP_QSTR_KEY_S), MP_ROM_INT(KEY_S) },
    { MP_ROM_QSTR(MP_QSTR_KEY_D), MP_ROM_INT(KEY_D) },
    { MP_ROM_QSTR(MP_QSTR_KEY_UP), MP_ROM_INT(KEY_UP) },
    { MP_ROM_QSTR(MP_QSTR_KEY_LEFT), MP_ROM_INT(KEY_LEFT) },
    { MP_ROM_QSTR(MP_QSTR_KEY_DOWN), MP_ROM_INT(KEY_DOWN) },
    { MP_ROM_QSTR(MP_QSTR_KEY_RIGHT), MP_ROM_INT(KEY_RIGHT) },
    { MP_ROM_QSTR(MP_QSTR_KEY_SPACE), MP_ROM_INT(KEY_SPACE) },
    { MP_ROM_QSTR(MP_QSTR_KEY_ENTER), MP_ROM_INT(KEY_ENTER) },
    { MP_ROM_QSTR(MP_QSTR_KEY_ESC), MP_ROM_INT(KEY_ESC) },
    { MP_ROM_QSTR(MP_QSTR_KEY_SHIFT), MP_ROM_INT(KEY_SHIFT) },
    { MP_ROM_QSTR(MP_QSTR_KEY_R), MP_ROM_INT(KEY_R) },
    { MP_ROM_QSTR(MP_QSTR_KEY_P), MP_ROM_INT(KEY_P) },
    { MP_ROM_QSTR(MP_QSTR_KEY_E), MP_ROM_INT(KEY_E) },
    { MP_ROM_QSTR(MP_QSTR_KEY_Q), MP_ROM_INT(KEY_Q) },

    // Mouse buttons
    { MP_ROM_QSTR(MP_QSTR_MOUSE_LEFT), MP_ROM_INT(MOUSE_LEFT) },
    { MP_ROM_QSTR(MP_QSTR_MOUSE_MIDDLE), MP_ROM_INT(MOUSE_MIDDLE) },
    { MP_ROM_QSTR(MP_QSTR_MOUSE_RIGHT), MP_ROM_INT(MOUSE_RIGHT) },

    // Command buffer API
    { MP_ROM_QSTR(MP_QSTR_clear_cmds), MP_ROM_PTR(&engine_clear_cmds_obj) },
    { MP_ROM_QSTR(MP_QSTR_cmd_clear), MP_ROM_PTR(&engine_cmd_clear_obj) },
    { MP_ROM_QSTR(MP_QSTR_cmd_rect), MP_ROM_PTR(&engine_cmd_rect_obj) },
    { MP_ROM_QSTR(MP_QSTR_cmd_rect_outline), MP_ROM_PTR(&engine_cmd_rect_outline_obj) },
    { MP_ROM_QSTR(MP_QSTR_cmd_circle), MP_ROM_PTR(&engine_cmd_circle_obj) },
    { MP_ROM_QSTR(MP_QSTR_cmd_sprite), MP_ROM_PTR(&engine_cmd_sprite_obj) },
    { MP_ROM_QSTR(MP_QSTR_cmd_line), MP_ROM_PTR(&engine_cmd_line_obj) },
    { MP_ROM_QSTR(MP_QSTR_get_buf_ptr), MP_ROM_PTR(&engine_get_buf_ptr_obj) },
    { MP_ROM_QSTR(MP_QSTR_get_buf_len), MP_ROM_PTR(&engine_get_buf_len_obj) },
    { MP_ROM_QSTR(MP_QSTR_get_buf_cap), MP_ROM_PTR(&engine_get_buf_cap_obj) },
    { MP_ROM_QSTR(MP_QSTR_get_dropped_cmds), MP_ROM_PTR(&engine_get_dropped_cmds_obj) },

    // Input & stats API
    { MP_ROM_QSTR(MP_QSTR_get_input_ptr), MP_ROM_PTR(&engine_get_input_ptr_obj) },
    { MP_ROM_QSTR(MP_QSTR_get_stats_ptr), MP_ROM_PTR(&engine_get_stats_ptr_obj) },
    { MP_ROM_QSTR(MP_QSTR_set_stats), MP_ROM_PTR(&engine_set_stats_obj) },
    { MP_ROM_QSTR(MP_QSTR_input_end_frame), MP_ROM_PTR(&engine_input_end_frame_obj) },
    { MP_ROM_QSTR(MP_QSTR_key_down), MP_ROM_PTR(&engine_key_down_obj) },
    { MP_ROM_QSTR(MP_QSTR_key_pressed), MP_ROM_PTR(&engine_key_pressed_obj) },
    { MP_ROM_QSTR(MP_QSTR_key_released), MP_ROM_PTR(&engine_key_released_obj) },
    { MP_ROM_QSTR(MP_QSTR_mouse_x), MP_ROM_PTR(&engine_mouse_x_obj) },
    { MP_ROM_QSTR(MP_QSTR_mouse_y), MP_ROM_PTR(&engine_mouse_y_obj) },
    { MP_ROM_QSTR(MP_QSTR_mouse_buttons), MP_ROM_PTR(&engine_mouse_buttons_obj) },
    { MP_ROM_QSTR(MP_QSTR_mouse_down), MP_ROM_PTR(&engine_mouse_down_obj) },
    { MP_ROM_QSTR(MP_QSTR_mouse_pressed), MP_ROM_PTR(&engine_mouse_pressed_obj) },
    { MP_ROM_QSTR(MP_QSTR_screen_width), MP_ROM_PTR(&engine_screen_width_obj) },
    { MP_ROM_QSTR(MP_QSTR_screen_height), MP_ROM_PTR(&engine_screen_height_obj) },
    { MP_ROM_QSTR(MP_QSTR_set_key_state), MP_ROM_PTR(&engine_set_key_state_obj) },
    { MP_ROM_QSTR(MP_QSTR_set_mouse_state), MP_ROM_PTR(&engine_set_mouse_state_obj) },
    { MP_ROM_QSTR(MP_QSTR_set_screen_size), MP_ROM_PTR(&engine_set_screen_size_obj) },

    // Collision & math helpers
    { MP_ROM_QSTR(MP_QSTR_aabb_overlap), MP_ROM_PTR(&engine_aabb_overlap_obj) },
    { MP_ROM_QSTR(MP_QSTR_aabb_resolve), MP_ROM_PTR(&engine_aabb_resolve_obj) },
    { MP_ROM_QSTR(MP_QSTR_circle_overlap), MP_ROM_PTR(&engine_circle_overlap_obj) },
    { MP_ROM_QSTR(MP_QSTR_circle_aabb_overlap), MP_ROM_PTR(&engine_circle_aabb_overlap_obj) },
    { MP_ROM_QSTR(MP_QSTR_point_in_rect), MP_ROM_PTR(&engine_point_in_rect_obj) },
    { MP_ROM_QSTR(MP_QSTR_vec_len), MP_ROM_PTR(&engine_vec_len_obj) },
    { MP_ROM_QSTR(MP_QSTR_vec_len_sq), MP_ROM_PTR(&engine_vec_len_sq_obj) },
    { MP_ROM_QSTR(MP_QSTR_vec_dist), MP_ROM_PTR(&engine_vec_dist_obj) },
    { MP_ROM_QSTR(MP_QSTR_vec_dist_sq), MP_ROM_PTR(&engine_vec_dist_sq_obj) },
    { MP_ROM_QSTR(MP_QSTR_vec_dot), MP_ROM_PTR(&engine_vec_dot_obj) },
    { MP_ROM_QSTR(MP_QSTR_lerp), MP_ROM_PTR(&engine_lerp_obj) },
    { MP_ROM_QSTR(MP_QSTR_clamp), MP_ROM_PTR(&engine_clamp_obj) },
    { MP_ROM_QSTR(MP_QSTR_rgba), MP_ROM_PTR(&engine_rgba_obj) },
    { MP_ROM_QSTR(MP_QSTR_Vec2), MP_ROM_PTR(&engine_type_vec2) },
};
static MP_DEFINE_CONST_DICT(engine_core_globals, engine_core_globals_table);

const mp_obj_module_t engine_core_user_cmodule = {
    .base = { &mp_type_module },
    .globals = (mp_obj_dict_t *)&engine_core_globals,
};

MP_REGISTER_MODULE(MP_QSTR_engine_core, engine_core_user_cmodule);
