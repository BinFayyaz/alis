# License terms: see repository root LICENSE.
"""World state and movement. Owns players and routes their requests.

The game is synchronous and takes its clocks as arguments, so every rule can
be tested without a network. Positions are Unreal centimetres.
"""

from __future__ import annotations

import json
import math
import random
import re
import time
from collections.abc import Callable
from pathlib import Path

from .combat import Combat
from .common import Refused, Vec, flat_distance, number, text
from .minigames import Match, Minigames
from .rewards import Rewards
from .social import Social
from .storage import NameTaken, Storage

RULES_PATH = Path(__file__).with_name("rules.json")
NAME_PATTERN = re.compile(r"[A-Za-z0-9_]{3,16}")
WORLD_PATTERN = re.compile(r"[A-Za-z0-9_/.\-]{1,200}")


class Player:
    def __init__(self, account: int, name: str, world: str, send: Callable[[dict], None]) -> None:
        self.id = account
        self.name = name
        self.world = world
        self.send = send
        self.pos: Vec = (0.0, 0.0, 0.0)
        self.vel: Vec = (0.0, 0.0, 0.0)
        self.yaw = 0.0
        self.spawn: Vec = (0.0, 0.0, 0.0)
        self.epoch = 0
        self.last_move = 0.0
        self.flat_budget = 0.0
        self.vertical_budget = 0.0
        self.grounding = False
        self.changed_tick = 0
        self.visible: set[int] = set()
        self.health = 0.0
        self.items: dict[str, int] = {}
        self.item_report = 0
        self.dead = False
        self.respawn_at = 0.0
        self.protected_until = 0.0
        self.next_attack = 0.0
        self.last_damage = -math.inf
        self.last_pvp = -math.inf
        self.last_attacker: int | None = None
        self.world_gains: list[tuple[float, int, bool]] = []
        self.match: Match | None = None

    @property
    def arena(self) -> Match | None:
        """The match this player is inside. Waiting in a lobby does not count."""
        return self.match if self.match and self.match.phase != "lobby" else None


class Game:
    def __init__(
        self,
        storage: Storage,
        rules: dict | None = None,
        rng: random.Random | None = None,
        utc_day: Callable[[], int] = lambda: int(time.time() // 86400),
    ) -> None:
        self.storage = storage
        self.rules = rules or json.loads(RULES_PATH.read_text(encoding="utf-8"))
        self.rng = rng or random.SystemRandom()
        self.utc_day = utc_day
        self.now = 0.0
        self.tick_number = 0
        self.last_save = 0.0
        self.players: dict[int, Player] = {}
        self.combat = Combat(self)
        self.social = Social(self)
        self.rewards = Rewards(self)
        self.minigames = Minigames(self)
        self.routes: dict[str, Callable[[Player, dict], None]] = {
            "move": self.move,
            "ping": lambda player, message: player.send({"t": "pong", "n": number(message, "n")}),
            **self.combat.routes(),
            **self.social.routes(),
            **self.rewards.routes(),
            **self.minigames.routes(),
        }

    # Session

    def join(self, message: dict, send: Callable[[dict], None], now: float) -> tuple[Player, Player | None]:
        """Admit a player. Returns the session and the older one it replaced."""
        self.now = now
        world = text(message, "world")
        if not WORLD_PATTERN.fullmatch(world):
            raise Refused("bad_world", "That world name is not valid.")
        reported = (number(message, "x"), number(message, "y"), number(message, "z"))
        yaw = number(message, "yaw")
        token = message.get("token")
        new_token = None
        if token:
            account = self.storage.authenticate(text(message, "token"))
            if account is None:
                raise Refused("bad_token", "This saved login is not known to the server.")
        else:
            name = text(message, "name")
            if not NAME_PATTERN.fullmatch(name):
                raise Refused("bad_name", "Names use 3 to 16 letters, digits or underscores.")
            if len(self.players) >= self.rules["max_players"]:
                raise Refused("server_full", "The server is full.")
            try:
                account, new_token = self.storage.register(
                    name, self.rules["combat"]["max_health"], self.rules["starter_items"]
                )
            except NameTaken:
                raise Refused("name_taken", "Another player already uses that name.") from None

        replaced = self.players.get(account["id"])
        if replaced is None and len(self.players) >= self.rules["max_players"]:
            raise Refused("server_full", "The server is full.")
        if replaced is not None:
            self.leave(replaced, now)
            account = self.storage.account(account["id"])

        player = Player(account["id"], account["name"], world, send)
        player.health = account["health"]
        player.items = self.storage.items(player.id)
        saved = self.storage.position(player.id, world)
        if saved:
            # Reconnecting must not work as a free teleport.
            player.pos = (saved["x"], saved["y"], saved["z"])
            player.spawn = (saved["spawn_x"], saved["spawn_y"], saved["spawn_z"])
            yaw = saved["yaw"]
        else:
            player.pos = player.spawn = reported
        player.yaw = yaw
        player.protected_until = now + self.rules["combat"]["spawn_protection"]
        self._refill_budgets(player)
        self.players[player.id] = player
        self.save(player)

        welcome = {
            "t": "welcome",
            "id": player.id,
            "name": player.name,
            "tick_rate": self.rules["tick_rate"],
            "health": player.health,
            "max_health": self.rules["combat"]["max_health"],
            "catalog": sorted(self.rules["items"]),
            "ground_speed": self.rules["movement"]["ground_speed"],
            "courses": sorted(self.rules["minigames"]["race"]["courses"]),
            "boards": self.rewards.boards(),
        }
        if new_token:
            welcome["token"] = new_token
        send(welcome)
        if saved:
            self.place(player, player.pos, yaw, "resume")
        self.send_items(player)
        self.combat.greet(player)
        self.social.greet(player)
        self.rewards.greet(player)
        self.minigames.greet(player)
        return player, replaced

    def leave(self, player: Player, now: float) -> None:
        self.now = now
        if self.players.get(player.id) is not player:
            return
        self.minigames.leave(player)
        self.combat.leave(player)
        self.social.leave(player)
        self.save(player)
        del self.players[player.id]
        for other in self.players.values():
            if player.id in other.visible:
                other.visible.discard(player.id)
                other.send({"t": "gone", "id": player.id})
        self.social.presence(player.id)

    def save(self, *players: Player) -> None:
        rows = []
        for player in players:
            # A match borrows its players; what is saved is where they return to.
            pos, yaw = player.match.return_place(player) if player.match else (player.pos, player.yaw)
            rows.append((player.id, player.world, player.health, pos, yaw, player.spawn))
        self.storage.save_sessions(rows)

    def handle(self, player: Player, message: dict, now: float) -> None:
        self.now = now
        kind = message.get("t")
        route = self.routes.get(kind) if isinstance(kind, str) else None
        try:
            if route is None:
                raise Refused("bad_message", "Unknown request.")
            route(player, message)
        except Refused as error:
            player.send({"t": "error", "code": error.code, "text": str(error), "for": str(kind)[:32]})

    def named(self, name: str) -> Player | None:
        folded = name.casefold()
        return next((p for p in self.players.values() if p.name.casefold() == folded), None)

    def in_world(self, world: str) -> list[Player]:
        return [p for p in self.players.values() if p.world == world]

    # Items

    def send_items(self, player: Player) -> None:
        # `ack` names the last client report this list includes.
        player.send({"t": "items", "items": player.items, "ack": player.item_report})

    def set_items(self, player: Player, items: dict[str, int]) -> None:
        self.storage.save_items(player.id, items)
        player.items = items
        self.send_items(player)

    # Movement

    def max_speed(self, player: Player) -> float:
        rules = self.rules["movement"]
        if rules["allow_preview_flight"] and not player.arena:
            return rules["preview_flight_speed"]
        return rules["ground_speed"]

    def _refill_budgets(self, player: Player) -> None:
        rules = self.rules["movement"]
        speed = self.max_speed(player)
        player.last_move = self.now
        player.flat_budget = speed * rules["burst_seconds"]
        player.vertical_budget = max(speed, rules["fall_speed"]) * rules["burst_seconds"]

    def move(self, player: Player, message: dict) -> None:
        # Moves sent before the player learned of a teleport carry an old epoch.
        if number(message, "e") != player.epoch or player.dead or self.minigames.frozen(player):
            return
        target = (number(message, "x"), number(message, "y"), number(message, "z"))
        yaw = number(message, "yaw")
        velocity = (number(message, "vx"), number(message, "vy"), number(message, "vz"))

        rules = self.rules["movement"]
        speed = self.max_speed(player)
        vertical_speed = max(speed, rules["fall_speed"])
        elapsed = self.now - player.last_move
        player.last_move = self.now
        player.flat_budget = min(player.flat_budget + elapsed * speed, speed * rules["burst_seconds"])
        player.vertical_budget = min(
            player.vertical_budget + elapsed * vertical_speed, vertical_speed * rules["burst_seconds"]
        )
        flat = flat_distance(target, player.pos)
        vertical = abs(target[2] - player.pos[2])
        # The client finds the ground after a server placement, so the first
        # height it reports there is not limited by falling speed.
        vertical_limit = 100000 if player.grounding else player.vertical_budget
        if flat > player.flat_budget or vertical > vertical_limit or not self.minigames.allows(player, target):
            self.place(player, player.pos, player.yaw, "move_refused", grounding=player.grounding)
            return
        player.flat_budget -= flat
        if not player.grounding:
            player.vertical_budget -= vertical
        player.grounding = False
        player.pos, player.yaw, player.vel = target, yaw, velocity
        player.changed_tick = self.tick_number + 1
        self.minigames.moved(player)

    def place(self, player: Player, pos: Vec, yaw: float, reason: str, grounding: bool = False) -> None:
        """Move a player by server decision."""
        player.pos, player.yaw, player.vel = pos, yaw, (0.0, 0.0, 0.0)
        player.epoch += 1
        player.grounding = grounding
        player.changed_tick = self.tick_number + 1
        if reason != "move_refused":
            self._refill_budgets(player)
        player.send(
            {"t": "place", "e": player.epoch, "x": pos[0], "y": pos[1], "z": pos[2], "yaw": yaw,
             "reason": reason, "ground": grounding}
        )

    # Time

    def tick(self, now: float) -> None:
        self.now = now
        self.tick_number += 1
        self.combat.tick()
        self.social.tick()
        self.minigames.tick()
        self._send_state()
        if now - self.last_save >= 30:
            self.last_save = now
            self.save(*self.players.values())

    def _send_state(self) -> None:
        radius = self.rules["interest_radius"]
        stamp = int(self.now * 1000)
        everyone = list(self.players.values())
        rows = {
            p.id: [p.id, *(round(v, 1) for v in (*p.pos, p.yaw, *p.vel)), round(p.health), int(p.dead)]
            for p in everyone
        }
        for viewer in everyone:
            updates = []
            for other in everyone:
                if other is viewer:
                    continue
                known = other.id in viewer.visible
                # A wider exit radius stops players at the edge from flickering.
                reach = radius * 1.1 if known else radius
                if other.world == viewer.world and flat_distance(viewer.pos, other.pos) <= reach:
                    if not known:
                        viewer.visible.add(other.id)
                        viewer.send({"t": "player", "id": other.id, "name": other.name})
                    if not known or other.changed_tick == self.tick_number:
                        updates.append(rows[other.id])
                elif known:
                    viewer.visible.discard(other.id)
                    viewer.send({"t": "gone", "id": other.id})
            if updates:
                viewer.send({"t": "state", "ms": stamp, "p": updates})
