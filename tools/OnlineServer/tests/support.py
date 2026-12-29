# License terms: see repository root LICENSE.
"""A game with a hand-driven clock and recorded messages."""

from __future__ import annotations

import copy
import json
import random

from online_server.game import RULES_PATH, Game, Player
from online_server.storage import Storage

RULES = json.loads(RULES_PATH.read_text(encoding="utf-8"))


class Table:
    def __init__(self, path: str = ":memory:", flight: bool = False) -> None:
        self.rules = copy.deepcopy(RULES)
        self.rules["movement"]["allow_preview_flight"] = flight
        self.day = 20000
        self.now = 1000.0
        self.storage = Storage(path)
        self.game = Game(self.storage, self.rules, random.Random(7), lambda: self.day)
        self.sent: dict[str, list[dict]] = {}
        self.tokens: dict[str, str] = {}

    def join(self, name: str, x: float = 0, y: float = 0, z: float = 0, world: str = "Kazan") -> Player:
        inbox = self.sent[name] = []
        hello = {"name": name, "world": world, "x": x, "y": y, "z": z, "yaw": 0}
        if name in self.tokens:
            hello["token"] = self.tokens[name]
        player, _ = self.game.join(hello, lambda message: inbox.append(copy.deepcopy(message)), self.now)
        self.tokens[name] = self.last(name, "welcome").get("token") or self.tokens[name]
        return player

    def veteran(self, name: str, **where) -> Player:
        """A player whose spawn protection has worn off."""
        player = self.join(name, **where)
        player.protected_until = 0
        return player

    def do(self, player: Player, request: str, **fields) -> None:
        self.game.handle(player, {"t": request, **fields}, self.now)

    def move(self, player: Player, x: float, y: float, z: float = 0, epoch: int | None = None) -> None:
        self.do(player, "move", e=player.epoch if epoch is None else epoch,
                x=x, y=y, z=z, yaw=player.yaw, vx=0, vy=0, vz=0)

    def walk(self, player: Player, x: float, y: float) -> None:
        """Cover any distance at a speed the rules allow."""
        while player.pos[:2] != (x, y):
            dx, dy = x - player.pos[0], y - player.pos[1]
            step = min(1.0, 100 / max(1e-9, (dx * dx + dy * dy) ** 0.5))
            target = (x, y) if step == 1.0 else (player.pos[0] + dx * step, player.pos[1] + dy * step)
            self.pass_time(0.1)
            self.move(player, *target)
            if player.pos[:2] != target:
                return  # refused, or the match ended and moved the player

    def pass_time(self, seconds: float) -> None:
        end = self.now + seconds
        while self.now < end - 1e-9:
            self.now = min(end, self.now + 0.05)
            self.game.tick(self.now)

    def befriend(self, a: Player, b: Player) -> None:
        self.do(a, "friend_add", name=b.name)
        self.do(b, "friend_reply", name=a.name, accept=True)

    def all(self, name: str, kind: str) -> list[dict]:
        return [m for m in self.sent[name] if m["t"] == kind]

    def last(self, name: str, kind: str) -> dict | None:
        found = self.all(name, kind)
        return found[-1] if found else None

    def error(self, name: str) -> str | None:
        found = self.last(name, "error")
        self.sent[name][:] = [m for m in self.sent[name] if m["t"] != "error"]
        return found and found["code"]
