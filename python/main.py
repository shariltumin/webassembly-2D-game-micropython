import math
import random
import engine_core
from engine import Color, Game
from entity import Entity, ParticlePool
from input import Keys, Mouse

TAG_WALL = 1
TAG_COIN = 2
TAG_ENEMY = 3

PLAYER_SIZE = 28.0
PLAYER_SPEED = 240.0
DASH_SPEED = 560.0
DASH_DURATION = 0.14
DASH_COOLDOWN = 0.85

COIN_SIZE = 20.0
ENEMY_SIZE = 26.0
MAX_COINS = 8
MAX_ENEMIES = 4

# Precomputed 8-direction burst unit vectors (zero per-frame trig)
BURST_DIRS = (
    (1.0, 0.0),
    (0.7071, 0.7071),
    (0.0, 1.0),
    (-0.7071, 0.7071),
    (-1.0, 0.0),
    (-0.7071, -0.7071),
    (0.0, -1.0),
    (0.7071, -0.7071),
)


class DemoGame(Game):
    """Playable verification demo: WASD/Arrows movement, coins, obstacles, sentinels."""

    __slots__ = (
        "player",
        "walls",
        "coins",
        "enemies",
        "particles",
        "score",
        "lives",
        "wave",
        "elapsed",
        "dash_timer",
        "dash_cd",
        "invuln_timer",
        "dash_dir_x",
        "dash_dir_y",
        "game_over",
    )

    def __init__(self):
        super().__init__(800, 600, Color.BG)
        self.player = Entity(386.0, 286.0, PLAYER_SIZE, PLAYER_SIZE, Color.PLAYER, engine_core.SPRITE_PLAYER)
        self.walls = []
        self.coins = []
        self.enemies = []
        self.particles = ParticlePool(72)
        self.score = 0
        self.lives = 3
        self.wave = 1
        self.elapsed = 0.0
        self.dash_timer = 0.0
        self.dash_cd = 0.0
        self.invuln_timer = 0.0
        self.dash_dir_x = 1.0
        self.dash_dir_y = 0.0
        self.game_over = False

    def init(self):
        self.entities.clear()
        self.walls.clear()
        self.coins.clear()
        self.enemies.clear()

        # Arena border walls (top, bottom, left, right) + interior obstacles
        wall_specs = (
            (0.0, 0.0, 800.0, 20.0),
            (0.0, 580.0, 800.0, 20.0),
            (0.0, 20.0, 20.0, 560.0),
            (780.0, 20.0, 20.0, 560.0),
            # Interior obstacle pillars
            (150.0, 120.0, 120.0, 28.0),
            (530.0, 120.0, 120.0, 28.0),
            (150.0, 452.0, 120.0, 28.0),
            (530.0, 452.0, 120.0, 28.0),
            (372.0, 170.0, 56.0, 80.0),
            (372.0, 350.0, 56.0, 80.0),
            (210.0, 270.0, 28.0, 60.0),
            (562.0, 270.0, 28.0, 60.0),
        )
        for wx, wy, ww, wh in wall_specs:
            w = Entity(wx, wy, ww, wh, Color.WALL, engine_core.SPRITE_WALL, TAG_WALL)
            self.walls.append(w)
            self.entities.append(w)

        # Pre-allocate coin pool
        for _ in range(MAX_COINS):
            c = Entity(0.0, 0.0, COIN_SIZE, COIN_SIZE, Color.COIN, engine_core.SPRITE_COIN, TAG_COIN)
            c.active = False
            self.coins.append(c)
            self.entities.append(c)

        # Pre-allocate sentinel enemy pool
        for _ in range(MAX_ENEMIES):
            e = Entity(0.0, 0.0, ENEMY_SIZE, ENEMY_SIZE, Color.ENEMY, engine_core.SPRITE_ENEMY, TAG_ENEMY)
            e.active = False
            self.enemies.append(e)
            self.entities.append(e)

        self.entities.append(self.player)
        self.reset_game()

    def reset_game(self):
        self.score = 0
        self.lives = 3
        self.wave = 1
        self.elapsed = 0.0
        self.dash_timer = 0.0
        self.dash_cd = 0.0
        self.invuln_timer = 1.0
        self.game_over = False
        self.paused = False
        self.player.x = 386.0
        self.player.y = 286.0
        self.player.active = True
        self.particles.clear()
        self._spawn_wave(1)

    def _is_clear_spot(self, x, y, w, h):
        for wall in self.walls:
            if engine_core.aabb_overlap(x, y, w, h, wall.x, wall.y, wall.w, wall.h):
                return False
        if engine_core.aabb_overlap(
            x, y, w, h,
            self.player.x - 36.0, self.player.y - 36.0,
            self.player.w + 72.0, self.player.h + 72.0,
        ):
            return False
        return True

    def _place_entity_free(self, ent):
        for _ in range(40):
            rx = float(random.randint(36, 740))
            ry = float(random.randint(36, 540))
            if self._is_clear_spot(rx, ry, ent.w, ent.h):
                ent.x = rx
                ent.y = ry
                ent.active = True
                return
        ent.x = 80.0
        ent.y = 80.0
        ent.active = True

    def _spawn_wave(self, wave_num):
        self.wave = wave_num
        coin_count = 5 + (wave_num % 4)
        if coin_count > MAX_COINS:
            coin_count = MAX_COINS

        for i in range(MAX_COINS):
            coin = self.coins[i]
            if i < coin_count:
                # Every 3rd coin on wave >= 2 is a high-value gem
                if wave_num >= 2 and (i % 3 == 2):
                    coin.sprite_id = engine_core.SPRITE_GEM
                    coin.color = Color.GEM
                else:
                    coin.sprite_id = engine_core.SPRITE_COIN
                    coin.color = Color.COIN
                self._place_entity_free(coin)
            else:
                coin.active = False

        enemy_count = 1 + (wave_num // 2)
        if enemy_count > MAX_ENEMIES:
            enemy_count = MAX_ENEMIES

        speed_base = 115.0 + wave_num * 18.0
        for i in range(MAX_ENEMIES):
            enemy = self.enemies[i]
            if i < enemy_count:
                self._place_entity_free(enemy)
                angle = 0.65 + i * 1.45
                enemy.vx = math.cos(angle) * speed_base
                enemy.vy = math.sin(angle) * speed_base
            else:
                enemy.active = False

    def _emit_burst(self, cx, cy, color, speed=150.0, size=5.0):
        for dx, dy in BURST_DIRS:
            self.particles.spawn(cx, cy, dx * speed, dy * speed, 0.38, size, color)

    def _update_player(self, dt):
        inp = self.input
        mx = inp.axis_pair(Keys.A, Keys.D, Keys.LEFT, Keys.RIGHT)
        my = inp.axis_pair(Keys.W, Keys.S, Keys.UP, Keys.DOWN)

        if mx != 0.0 or my != 0.0:
            length = engine_core.vec_len(mx, my)
            mx /= length
            my /= length
            self.dash_dir_x = mx
            self.dash_dir_y = my

        if self.dash_cd > 0.0:
            self.dash_cd -= dt
            if self.dash_cd < 0.0:
                self.dash_cd = 0.0

        if inp.pressed(Keys.SPACE) and self.dash_cd <= 0.0:
            self.dash_timer = DASH_DURATION
            self.dash_cd = DASH_COOLDOWN
            self._emit_burst(
                self.player.center_x(),
                self.player.center_y(),
                Color.PLAYER_DASH,
                110.0,
                4.0,
            )

        if self.dash_timer > 0.0:
            self.dash_timer -= dt
            vx = self.dash_dir_x * DASH_SPEED
            vy = self.dash_dir_y * DASH_SPEED
        else:
            vx = mx * PLAYER_SPEED
            vy = my * PLAYER_SPEED

        p = self.player
        p.x += vx * dt
        p.y += vy * dt

        for wall in self.walls:
            p.resolve_aabb(wall)

        # Mouse click emits a small pointer pulse (verifies mouse input end-to-end)
        if inp.mouse_pressed(Mouse.LEFT):
            self._emit_burst(inp.mouse_x, inp.mouse_y, Color.WHITE, 90.0, 3.5)

    def _update_enemies(self, dt):
        for enemy in self.enemies:
            if not enemy.active:
                continue
            enemy.x += enemy.vx * dt
            enemy.y += enemy.vy * dt
            for wall in self.walls:
                mtv = engine_core.aabb_resolve(
                    enemy.x, enemy.y, enemy.w, enemy.h,
                    wall.x, wall.y, wall.w, wall.h,
                )
                if mtv is not None:
                    enemy.x += mtv[0]
                    enemy.y += mtv[1]
                    if mtv[0] != 0.0:
                        enemy.vx = -enemy.vx
                    if mtv[1] != 0.0:
                        enemy.vy = -enemy.vy

    def _check_pickups_and_hazards(self):
        p = self.player
        remaining_coins = 0

        for coin in self.coins:
            if not coin.active:
                continue
            if p.overlaps(coin):
                coin.active = False
                pts = 25 if coin.sprite_id == engine_core.SPRITE_GEM else 10
                self.score += pts
                self._emit_burst(coin.center_x(), coin.center_y(), coin.color, 165.0, 5.5)
            else:
                remaining_coins += 1

        if remaining_coins == 0:
            self.score += 50
            self._spawn_wave(self.wave + 1)

        if self.invuln_timer <= 0.0 and self.dash_timer <= 0.0:
            px = p.center_x()
            py = p.center_y()
            pr = p.w * 0.42
            for enemy in self.enemies:
                if not enemy.active:
                    continue
                if engine_core.circle_aabb_overlap(
                    px, py, pr, enemy.x, enemy.y, enemy.w, enemy.h
                ):
                    self.lives -= 1
                    self.invuln_timer = 1.4
                    self._emit_burst(px, py, Color.ENEMY, 210.0, 6.0)
                    if self.lives <= 0:
                        self.lives = 0
                        self.game_over = True
                    break

    def update(self, dt):
        inp = self.input
        if inp.pressed(Keys.R):
            self.reset_game()
            self._sync_stats()
            return

        if inp.pressed(Keys.P) and not self.game_over:
            self.paused = not self.paused

        if self.paused or self.game_over:
            self.particles.update(dt)
            self._sync_stats()
            return

        self.elapsed += dt
        if self.invuln_timer > 0.0:
            self.invuln_timer -= dt
            if self.invuln_timer < 0.0:
                self.invuln_timer = 0.0

        self._update_player(dt)
        self._update_enemies(dt)
        self._check_pickups_and_hazards()
        self.particles.update(dt)
        self._sync_stats()

    def _sync_stats(self):
        active = self.active_entity_count() + self.particles.alive_count
        engine_core.set_stats(active, self.score, self.lives, self.wave)

    def draw(self):
        engine_core.cmd_clear(Color.BG)

        # Subtle arena grid
        cmd_line = engine_core.cmd_line
        for gx in range(40, 800, 40):
            cmd_line(float(gx), 20.0, float(gx), 580.0, Color.GRID, 1.0)
        for gy in range(40, 600, 40):
            cmd_line(20.0, float(gy), 780.0, float(gy), Color.GRID, 1.0)

        # Walls
        cmd_rect = engine_core.cmd_rect
        cmd_outline = engine_core.cmd_rect_outline
        for wall in self.walls:
            cmd_rect(wall.x, wall.y, wall.w, wall.h, wall.color)
            cmd_outline(wall.x, wall.y, wall.w, wall.h, Color.WALL_EDGE, 1.0)

        # Coins with gentle vertical bobbing
        cmd_sprite = engine_core.cmd_sprite
        bob = math.sin(self.elapsed * 5.0) * 3.0
        for coin in self.coins:
            if coin.active:
                cmd_sprite(
                    coin.sprite_id,
                    coin.x,
                    coin.y + bob,
                    coin.w,
                    coin.h,
                    coin.color,
                )

        # Enemies
        for enemy in self.enemies:
            if enemy.active:
                cmd_sprite(
                    enemy.sprite_id,
                    enemy.x,
                    enemy.y,
                    enemy.w,
                    enemy.h,
                    enemy.color,
                )

        # Particles
        self.particles.draw()

        # Player (blinks while invulnerable)
        if not self.game_over:
            blink_hide = self.invuln_timer > 0.0 and (int(self.invuln_timer * 14.0) & 1) == 1
            if not blink_hide:
                tint = Color.PLAYER_DASH if self.dash_timer > 0.0 else Color.PLAYER
                cmd_sprite(
                    self.player.sprite_id,
                    self.player.x,
                    self.player.y,
                    self.player.w,
                    self.player.h,
                    tint,
                )

        # Crosshair reticle at mouse position
        mx = self.input.mouse_x
        my = self.input.mouse_y
        if mx > 0.0 and my > 0.0:
            engine_core.cmd_circle(mx, my, 3.0, Color.MUTED)

        # Dash cooldown bar (top-left inside arena)
        dash_ratio = 1.0 - (self.dash_cd / DASH_COOLDOWN)
        cmd_rect(28.0, 28.0, 96.0, 8.0, Color.HUD_BG)
        cmd_rect(28.0, 28.0, 96.0 * dash_ratio, 8.0, Color.PLAYER_DASH if dash_ratio >= 1.0 else Color.GREEN)
        cmd_outline(28.0, 28.0, 96.0, 8.0, Color.WALL_EDGE, 1.0)

        # Game over / paused indicator bar in center
        if self.game_over:
            cmd_rect(240.0, 260.0, 320.0, 80.0, Color.HUD_BG)
            cmd_outline(240.0, 260.0, 320.0, 80.0, Color.ENEMY, 2.0)
        elif self.paused:
            cmd_rect(280.0, 270.0, 240.0, 60.0, Color.HUD_BG)
            cmd_outline(280.0, 270.0, 240.0, 60.0, Color.PLAYER, 2.0)


game = DemoGame()


def init_game():
    game.init()
    return (
        engine_core.get_buf_ptr(),
        engine_core.get_input_ptr(),
        engine_core.get_stats_ptr(),
    )


def step(dt):
    return game.step(dt)
