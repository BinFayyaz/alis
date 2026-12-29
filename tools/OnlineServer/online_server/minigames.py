# License terms: see repository root LICENSE.
"""Races and deathmatch arenas.

A match is built around the place where its host stands. It moves through
lobby, countdown and running, and returns everyone when it ends.
"""

from __future__ import annotations

import itertools
import math
from typing import TYPE_CHECKING

from .common import Refused, Vec, flat_distance, number, text

if TYPE_CHECKING:
    from .game import Game, Player


class Match:
    kind = ""

    def __init__(self, game: Game, match_id: int, host: Player, course: str) -> None:
        self.game = game
        self.rules = game.rules["minigames"]
        self.id = match_id
        self.world = host.world
        self.host = host
        self.course = course
        self.origin = host.pos
        self.yaw = host.yaw
        self.phase = "lobby"
        self.deadline = game.now + self.rules["lobby_seconds"]
        self.started = 0.0
        self.players: list[Player] = []
        self.returns: dict[int, tuple[Vec, float]] = {}

    def return_place(self, player: Player) -> tuple[Vec, float]:
        return self.returns.get(player.id, (player.pos, player.yaw))

    def around(self, forward: float, right: float) -> Vec:
        angle = math.radians(self.yaw)
        x, y, z = self.origin
        return (
            x + forward * math.cos(angle) - right * math.sin(angle),
            y + forward * math.sin(angle) + right * math.cos(angle),
            z,
        )

    def broadcast(self, message: dict) -> None:
        for player in list(self.players):
            player.send(message)

    def describe(self) -> dict:
        return {
            "t": "match",
            "id": self.id,
            "kind": self.kind,
            "course": self.course,
            "phase": self.phase,
            "host": self.host.name,
            "seconds": max(0, math.ceil(self.deadline - self.game.now)),
            "players": [p.name for p in self.players],
            **self.details(),
        }

    def begin_countdown(self) -> None:
        self.phase = "countdown"
        self.deadline = self.game.now + self.rules["countdown_seconds"]
        for index, player in enumerate(self.players):
            self.returns[player.id] = (player.pos, player.yaw)
            self.game.combat.restore(player)
            self._place_at_start(player, index)
        self.broadcast(self.describe())

    def begin(self) -> None:
        self.phase = "running"
        self.started = self.game.now
        self.deadline = self.game.now + self.rules[self.kind]["time_limit"]
        for index, player in enumerate(self.players):
            self._place_at_start(player, index)
        self.broadcast(self.describe())

    def _place_at_start(self, player: Player, index: int) -> None:
        pos, yaw = self.start_place(index)
        self.game.place(player, pos, yaw, "match", grounding=True)

    def release(self, player: Player) -> None:
        """Take a player out and put them back where they came from."""
        self.players.remove(player)
        player.match = None
        if player.id in self.returns:
            pos, yaw = self.returns.pop(player.id)
            self.game.combat.restore(player)
            self.game.place(player, pos, yaw, "match_over")

    def result_message(self, results: list[dict]) -> dict:
        return {"t": "match_over", "id": self.id, "kind": self.kind, "course": self.course, "results": results}

    # Kind-specific behaviour

    def details(self) -> dict:
        return {}

    def start_place(self, index: int) -> tuple[Vec, float]:
        raise NotImplementedError

    def respawn_place(self, player: Player) -> tuple[Vec, float]:
        raise NotImplementedError

    def respawn_seconds(self) -> float:
        return self.rules["deathmatch"]["respawn_seconds"]

    def allows_damage(self) -> bool:
        return False

    def allows_position(self, pos: Vec) -> bool:
        return True

    def killed(self, victim: Player, killer: Player | None) -> None:
        pass

    def moved(self, player: Player) -> None:
        pass

    def finished(self) -> bool:
        return self.game.now >= self.deadline

    def settle(self) -> list[dict]:
        """Record scores, pay rewards and return the ranked results."""
        raise NotImplementedError


class Race(Match):
    kind = "race"

    def __init__(self, *args) -> None:
        super().__init__(*args)
        self.checkpoints = [self.around(*point) for point in self.rules["race"]["courses"][self.course]]
        self.progress: dict[int, int] = {}
        self.finishers: list[tuple[Player, int]] = []
        self.entrants = 0

    def details(self) -> dict:
        return {"checkpoints": self.checkpoints, "radius": self.rules["race"]["checkpoint_radius"]}

    def begin(self) -> None:
        self.progress = {player.id: 0 for player in self.players}
        self.entrants = len(self.players)
        super().begin()

    def start_place(self, index: int) -> tuple[Vec, float]:
        return self.around(-200 * (index // 4), 200 * (index % 4 - 1.5)), self.yaw

    def respawn_place(self, player: Player) -> tuple[Vec, float]:
        passed = self.progress.get(player.id, 0)
        return (self.checkpoints[passed - 1] if passed else self.origin), self.yaw

    def moved(self, player: Player) -> None:
        index = self.progress.get(player.id, 0)
        if self.phase != "running" or index >= len(self.checkpoints):
            return
        if flat_distance(player.pos, self.checkpoints[index]) > self.rules["race"]["checkpoint_radius"]:
            return
        self.progress[player.id] = index + 1
        elapsed = int((self.game.now - self.started) * 1000)
        self.broadcast({
            "t": "checkpoint", "id": player.id, "name": player.name,
            "passed": index + 1, "total": len(self.checkpoints), "ms": elapsed,
        })
        if index + 1 == len(self.checkpoints):
            self.finishers.append((player, elapsed))
            if len(self.finishers) == 1:
                self.deadline = min(self.deadline, self.game.now + self.rules["race"]["finish_grace"])

    def finished(self) -> bool:
        done = {player.id for player, _ in self.finishers}
        return super().finished() or all(player.id in done for player in self.players)

    def settle(self) -> list[dict]:
        results = []
        for place, (player, elapsed) in enumerate(self.finishers, 1):
            self.game.storage.best_time(f"race_time_{self.course}", player.id, elapsed)
            # A solo run is a time trial: it ranks but cannot win or pay.
            if self.entrants >= 2:
                if place == 1:
                    self.game.storage.add_score("race_wins", player.id)
                if player in self.players:
                    self.game.rewards.pay_match(player, place)
            results.append({"place": place, "name": player.name, "ms": elapsed})
        done = {player.id for player, _ in self.finishers}
        results += [{"place": 0, "name": p.name, "ms": 0} for p in self.players if p.id not in done]
        return results


class Deathmatch(Match):
    kind = "deathmatch"

    def __init__(self, *args) -> None:
        super().__init__(*args)
        self.score: dict[int, list[int]] = {}  # kills, deaths

    def details(self) -> dict:
        return {
            "center": self.origin,
            "radius": self.rules["deathmatch"]["arena_radius"],
            "kill_limit": self.rules["deathmatch"]["kill_limit"],
        }

    def begin(self) -> None:
        self.score = {player.id: [0, 0] for player in self.players}
        super().begin()

    def _ring(self, angle: float) -> tuple[Vec, float]:
        distance = self.rules["deathmatch"]["arena_radius"] * 0.7
        pos = self.around(distance * math.cos(angle), distance * math.sin(angle))
        return pos, self.yaw + math.degrees(angle) + 180

    def start_place(self, index: int) -> tuple[Vec, float]:
        return self._ring(2 * math.pi * index / max(1, len(self.players)))

    def respawn_place(self, player: Player) -> tuple[Vec, float]:
        return self._ring(self.game.rng.random() * 2 * math.pi)

    def allows_damage(self) -> bool:
        return self.phase == "running"

    def allows_position(self, pos: Vec) -> bool:
        return flat_distance(pos, self.origin) <= self.rules["deathmatch"]["arena_radius"]

    def killed(self, victim: Player, killer: Player | None) -> None:
        if self.phase != "running":
            return
        self.score[victim.id][1] += 1
        if killer and killer.id in self.score:
            self.score[killer.id][0] += 1
        self.broadcast({
            "t": "score",
            "rows": [{"name": p.name, "kills": self.score[p.id][0], "deaths": self.score[p.id][1]}
                     for p in self.ranking()],
        })

    def ranking(self) -> list[Player]:
        return sorted(self.players, key=lambda p: (-self.score[p.id][0], self.score[p.id][1]))

    def finished(self) -> bool:
        limit = self.rules["deathmatch"]["kill_limit"]
        return (
            super().finished()
            or len(self.players) < 2
            or any(self.score[p.id][0] >= limit for p in self.players)
        )

    def settle(self) -> list[dict]:
        results = []
        place, previous = 0, None
        for index, player in enumerate(self.ranking(), 1):
            kills, deaths = self.score[player.id]
            # Equal scores share a place, so a tie has no hidden winner.
            if (kills, deaths) != previous:
                place, previous = index, (kills, deaths)
            if kills:
                self.game.storage.add_score("deathmatch_kills", player.id, kills)
                if place == 1:
                    self.game.storage.add_score("deathmatch_wins", player.id)
                self.game.rewards.pay_match(player, place)
            results.append({"place": place, "name": player.name, "kills": kills, "deaths": deaths})
        return results


KINDS = {Race.kind: Race, Deathmatch.kind: Deathmatch}


class Minigames:
    def __init__(self, game: Game) -> None:
        self.game = game
        self.rules = game.rules["minigames"]
        self.matches: dict[int, Match] = {}
        self.match_ids = itertools.count(1)

    def routes(self) -> dict:
        return {
            "match_create": self.create,
            "match_join": self.join,
            "match_start": self.start,
            "match_leave": lambda player, message: self.leave(player),
            "matches": lambda player, message: self.send_list(player),
        }

    def greet(self, player: Player) -> None:
        self.send_list(player)

    # Questions the other rules ask

    def frozen(self, player: Player) -> bool:
        return player.match is not None and player.match.phase == "countdown"

    def allows(self, player: Player, pos: Vec) -> bool:
        match = player.match
        return match is None or match.phase != "running" or match.allows_position(pos)

    def moved(self, player: Player) -> None:
        if player.match:
            player.match.moved(player)

    def fixed_damage(self, player: Player) -> float | None:
        """Everyone hits equally hard in a match, whatever they own."""
        return self.rules["deathmatch"]["damage"] if player.arena else None

    # Requests

    def _check_free(self, player: Player) -> None:
        if player.match:
            raise Refused("in_match", "Leave your current match first.")
        if player.dead or self.game.combat.in_combat(player):
            raise Refused("in_combat", "You cannot join while you are dead or in a fight.")

    def create(self, player: Player, message: dict) -> None:
        self._check_free(player)
        kind = text(message, "kind")
        course = text(message, "course") if kind == Race.kind else "arena"
        if kind not in KINDS or (kind == Race.kind and course not in self.rules["race"]["courses"]):
            raise Refused("no_minigame", "That minigame does not exist.")
        match = KINDS[kind](self.game, next(self.match_ids), player, course)
        self.matches[match.id] = match
        self._enter(player, match)

    def join(self, player: Player, message: dict) -> None:
        self._check_free(player)
        match = self.matches.get(int(number(message, "id")))
        if match is None or match.world != player.world or match.phase != "lobby":
            raise Refused("match_closed", "That match is no longer open.")
        if len(match.players) >= self.rules["max_players"]:
            raise Refused("match_full", "That match is full.")
        self._enter(player, match)

    def _enter(self, player: Player, match: Match) -> None:
        match.players.append(player)
        player.match = match
        match.broadcast(match.describe())
        self._list_changed(match.world)

    def start(self, player: Player, message: dict) -> None:
        match = player.match
        if match is None or match.host is not player or match.phase != "lobby":
            raise Refused("not_host", "Only the host of an open match can start it.")
        minimum = 1 if match.kind == Race.kind else self.rules["min_players"]
        if len(match.players) < minimum:
            raise Refused("need_players", f"A {match.kind} needs {minimum} players.")
        for member in match.players:
            if member.dead or self.game.combat.in_combat(member):
                raise Refused("in_combat", f"{member.name} is dead or in a fight.")
        match.begin_countdown()
        self._list_changed(match.world)

    def leave(self, player: Player) -> None:
        match = player.match
        if match is None:
            return
        match.release(player)
        player.send({"t": "match_left", "id": match.id})
        if not match.players or (match.phase == "lobby" and match.host is player):
            self._close(match, "The host closed the match.")
        else:
            match.broadcast(match.describe())
            self._list_changed(match.world)

    def _close(self, match: Match, reason: str) -> None:
        for player in list(match.players):
            match.release(player)
            player.send({"t": "match_left", "id": match.id})
            player.send({"t": "notice", "text": reason})
        del self.matches[match.id]
        self._list_changed(match.world)

    # Listing

    def send_list(self, player: Player) -> None:
        player.send({"t": "matches", "matches": [
            {"id": m.id, "kind": m.kind, "course": m.course, "host": m.host.name, "players": len(m.players)}
            for m in self.matches.values() if m.world == player.world and m.phase == "lobby"
        ]})

    def _list_changed(self, world: str) -> None:
        for player in self.game.in_world(world):
            self.send_list(player)

    # Time

    def tick(self) -> None:
        for match in list(self.matches.values()):
            if match.phase == "running":
                if match.finished():
                    message = match.result_message(match.settle())
                    match.broadcast(message)
                    for player in list(match.players):
                        match.release(player)
                    del self.matches[match.id]
            elif self.game.now >= match.deadline:
                if match.phase == "countdown":
                    match.begin()
                else:
                    self._close(match, "The match was not started in time.")
