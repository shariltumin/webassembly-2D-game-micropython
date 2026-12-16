import engine_core
from input import Input


class Color:
    BG = 0x0B1020FF
    GRID = 0x162038FF
    WALL = 0x334155FF
    WALL_EDGE = 0x64748BFF
    PLAYER = 0x38BDF8FF
    PLAYER_DASH = 0x7DD3FCFF
    COIN = 0xFACC15FF
    GEM = 0xA855F7FF
    ENEMY = 0xF43F5EFF
    GREEN = 0x22C55EFF
    WHITE = 0xF8FAFCFF
    MUTED = 0x94A3B8FF
    HUD_BG = 0x0F172ACC

    @staticmethod
    def rgba(r, g, b, a=255):
        return engine_core.rgba(r, g, b, a)


class Game:
    """Base game class providing init/update/draw lifecycle and C buffer integration."""

    __slots__ = ("width", "height", "clear_color", "input", "entities", "paused")

    def __init__(self, width=800, height=600, clear_color=Color.BG):
        self.width = width
        self.height = height
        self.clear_color = clear_color
        self.input = Input()
        self.entities = []
        self.paused = False

    def init(self):
        """Called once before the game loop starts."""
        pass

    def update(self, dt):
        """Update simulation state by dt seconds."""
        for ent in self.entities:
            if ent.active:
                ent.update(dt)

    def draw(self):
        """Queue draw commands into engine_core's flat command buffer."""
        engine_core.cmd_clear(self.clear_color)
        for ent in self.entities:
            if ent.active:
                ent.draw()

    def add_entity(self, entity):
        self.entities.append(entity)
        return entity

    def active_entity_count(self):
        count = 0
        for ent in self.entities:
            if ent.active:
                count += 1
        return count

    def clear(self, color=None):
        engine_core.cmd_clear(self.clear_color if color is None else color)

    def rect(self, x, y, w, h, color):
        engine_core.cmd_rect(x, y, w, h, color)

    def rect_outline(self, x, y, w, h, color, line_width=1.0):
        engine_core.cmd_rect_outline(x, y, w, h, color, line_width)

    def circle(self, x, y, r, color):
        engine_core.cmd_circle(x, y, r, color)

    def sprite(self, sprite_id, x, y, w, h, tint=0xFFFFFFFF):
        engine_core.cmd_sprite(sprite_id, x, y, w, h, tint)

    def line(self, x1, y1, x2, y2, color, width=1.0):
        engine_core.cmd_line(x1, y1, x2, y2, color, width)

    def step(self, dt):
        """Execute one frame: clear commands, update, draw, and latch input."""
        engine_core.clear_cmds()
        self.update(dt)
        self.draw()
        self.input.end_frame()
        return engine_core.get_buf_len()
