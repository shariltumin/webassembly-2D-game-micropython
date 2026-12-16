import engine_core


class Entity:
    """Lightweight 2D game entity using __slots__ for minimal GC pressure."""

    __slots__ = (
        "x",
        "y",
        "w",
        "h",
        "vx",
        "vy",
        "color",
        "sprite_id",
        "active",
        "tag",
    )

    def __init__(
        self,
        x=0.0,
        y=0.0,
        w=16.0,
        h=16.0,
        color=0xFFFFFFFF,
        sprite_id=0,
        tag=0,
    ):
        self.x = float(x)
        self.y = float(y)
        self.w = float(w)
        self.h = float(h)
        self.vx = 0.0
        self.vy = 0.0
        self.color = color
        self.sprite_id = sprite_id
        self.active = True
        self.tag = tag

    def center_x(self):
        return self.x + self.w * 0.5

    def center_y(self):
        return self.y + self.h * 0.5

    def overlaps(self, other):
        if not self.active or not other.active:
            return False
        return engine_core.aabb_overlap(
            self.x, self.y, self.w, self.h,
            other.x, other.y, other.w, other.h,
        )

    def resolve_aabb(self, other):
        if not self.active or not other.active:
            return False
        mtv = engine_core.aabb_resolve(
            self.x, self.y, self.w, self.h,
            other.x, other.y, other.w, other.h,
        )
        if mtv is None:
            return False
        self.x += mtv[0]
        self.y += mtv[1]
        return True

    def update(self, dt):
        self.x += self.vx * dt
        self.y += self.vy * dt

    def draw(self):
        if not self.active:
            return
        if self.sprite_id > 0:
            engine_core.cmd_sprite(
                self.sprite_id, self.x, self.y, self.w, self.h, self.color
            )
        else:
            engine_core.cmd_rect(self.x, self.y, self.w, self.h, self.color)


class ParticlePool:
    """Fixed-capacity particle pool with zero per-frame heap allocations."""

    __slots__ = (
        "cap",
        "active",
        "x",
        "y",
        "vx",
        "vy",
        "life",
        "max_life",
        "size",
        "color",
        "alive_count",
        "_cursor",
    )

    def __init__(self, capacity=64):
        self.cap = capacity
        self.active = [False] * capacity
        self.x = [0.0] * capacity
        self.y = [0.0] * capacity
        self.vx = [0.0] * capacity
        self.vy = [0.0] * capacity
        self.life = [0.0] * capacity
        self.max_life = [1.0] * capacity
        self.size = [4.0] * capacity
        self.color = [0xFFFFFFFF] * capacity
        self.alive_count = 0
        self._cursor = 0

    def spawn(self, x, y, vx, vy, life, size, color):
        cap = self.cap
        active = self.active
        idx = self._cursor
        for _ in range(cap):
            if not active[idx]:
                active[idx] = True
                self.x[idx] = x
                self.y[idx] = y
                self.vx[idx] = vx
                self.vy[idx] = vy
                self.life[idx] = life
                self.max_life[idx] = life if life > 0.0 else 0.001
                self.size[idx] = size
                self.color[idx] = color
                self._cursor = (idx + 1) % cap
                return
            idx = (idx + 1) % cap

        # Overwrite oldest slot when pool is saturated
        idx = self._cursor
        active[idx] = True
        self.x[idx] = x
        self.y[idx] = y
        self.vx[idx] = vx
        self.vy[idx] = vy
        self.life[idx] = life
        self.max_life[idx] = life if life > 0.0 else 0.001
        self.size[idx] = size
        self.color[idx] = color
        self._cursor = (idx + 1) % cap

    def clear(self):
        active = self.active
        for i in range(self.cap):
            active[i] = False
        self.alive_count = 0

    def update(self, dt):
        active = self.active
        px = self.x
        py = self.y
        pvx = self.vx
        pvy = self.vy
        life = self.life
        alive = 0
        drag = 1.0 - 2.5 * dt
        if drag < 0.0:
            drag = 0.0
        for i in range(self.cap):
            if active[i]:
                rem = life[i] - dt
                if rem <= 0.0:
                    active[i] = False
                else:
                    life[i] = rem
                    pvx[i] *= drag
                    pvy[i] *= drag
                    px[i] += pvx[i] * dt
                    py[i] += pvy[i] * dt
                    alive += 1
        self.alive_count = alive

    def draw(self):
        active = self.active
        px = self.x
        py = self.y
        life = self.life
        max_life = self.max_life
        size = self.size
        color = self.color
        cmd_circle = engine_core.cmd_circle
        for i in range(self.cap):
            if active[i]:
                t = life[i] / max_life[i]
                cmd_circle(px[i], py[i], size[i] * t, color[i])
