import engine_core


class Keys:
    W = engine_core.KEY_W
    A = engine_core.KEY_A
    S = engine_core.KEY_S
    D = engine_core.KEY_D
    UP = engine_core.KEY_UP
    LEFT = engine_core.KEY_LEFT
    DOWN = engine_core.KEY_DOWN
    RIGHT = engine_core.KEY_RIGHT
    SPACE = engine_core.KEY_SPACE
    ENTER = engine_core.KEY_ENTER
    ESC = engine_core.KEY_ESC
    SHIFT = engine_core.KEY_SHIFT
    R = engine_core.KEY_R
    P = engine_core.KEY_P
    E = engine_core.KEY_E
    Q = engine_core.KEY_Q


class Mouse:
    LEFT = engine_core.MOUSE_LEFT
    MIDDLE = engine_core.MOUSE_MIDDLE
    RIGHT = engine_core.MOUSE_RIGHT


class Input:
    """Zero-allocation input reader backed by shared C memory."""

    __slots__ = ()

    def down(self, key):
        return engine_core.key_down(key)

    def pressed(self, key):
        return engine_core.key_pressed(key)

    def released(self, key):
        return engine_core.key_released(key)

    def axis(self, neg_key, pos_key):
        val = 0.0
        if engine_core.key_down(neg_key):
            val -= 1.0
        if engine_core.key_down(pos_key):
            val += 1.0
        return val

    def axis_pair(self, neg_a, pos_a, neg_b, pos_b):
        val = 0.0
        if engine_core.key_down(neg_a) or engine_core.key_down(neg_b):
            val -= 1.0
        if engine_core.key_down(pos_a) or engine_core.key_down(pos_b):
            val += 1.0
        return val

    @property
    def mouse_x(self):
        return engine_core.mouse_x()

    @property
    def mouse_y(self):
        return engine_core.mouse_y()

    def mouse_down(self, button=Mouse.LEFT):
        return engine_core.mouse_down(button)

    def mouse_pressed(self, button=Mouse.LEFT):
        return engine_core.mouse_pressed(button)

    @property
    def screen_width(self):
        return engine_core.screen_width()

    @property
    def screen_height(self):
        return engine_core.screen_height()

    def end_frame(self):
        engine_core.input_end_frame()
