# License terms: see repository root LICENSE.
"""Daily bonus, match rewards and leaderboards."""

from __future__ import annotations

from typing import TYPE_CHECKING

from .combat import merged
from .common import Refused, text

if TYPE_CHECKING:
    from .game import Game, Player


class Rewards:
    def __init__(self, game: Game) -> None:
        self.game = game
        self.daily = game.rules["daily"]
        self.matches = game.rules["minigames"]

    def routes(self) -> dict:
        return {"daily_claim": self.claim_daily, "leaderboard": self.leaderboard}

    def greet(self, player: Player) -> None:
        self._send_daily(player)

    def _rare_item(self) -> str:
        drops = self.game.rules["rare_drops"]
        return self.game.rng.choices(list(drops), weights=list(drops.values()))[0]

    # Daily bonus

    def _streak(self, player: Player) -> tuple[bool, int]:
        """Whether today is unclaimed, and the streak a claim today would reach."""
        row = self.game.storage.account(player.id)
        day = self.game.utc_day()
        if row["daily_day"] >= day:
            return False, row["daily_streak"]
        return True, row["daily_streak"] + 1 if row["daily_day"] == day - 1 else 1

    def _send_daily(self, player: Player) -> None:
        available, streak = self._streak(player)
        player.send({"t": "daily", "available": available, "streak": streak})

    def claim_daily(self, player: Player, message: dict) -> None:
        available, streak = self._streak(player)
        if not available:
            raise Refused("daily_claimed", "You already took today's bonus. Come back tomorrow.")
        rewards = self.daily["streak_rewards"]
        items = dict(rewards[(streak - 1) % len(rewards)])
        chance = self.daily["rare_chance"] + self.daily["rare_chance_per_streak_day"] * min(streak, 7)
        rare = ""
        if streak % self.daily["guaranteed_rare_every"] == 0 or self.game.rng.random() < chance:
            rare = self._rare_item()
            items = merged(items, {rare: 1})
        total = merged(player.items, items)
        self.game.storage.claim_daily(player.id, self.game.utc_day(), streak, total)
        player.items = total
        self.game.send_items(player)
        player.send({"t": "reward", "source": "daily", "items": items, "rare": rare, "streak": streak})
        self._send_daily(player)

    # Matches

    def pay_match(self, player: Player, place: int) -> None:
        """Pay for a finishing place, up to the daily limit of paid matches."""
        day = self.game.utc_day()
        row = self.game.storage.account(player.id)
        count = row["rewarded_count"] if row["rewarded_day"] == day else 0
        if count >= self.matches["rewarded_matches_per_day"]:
            player.send({"t": "notice", "text": "You reached today's limit of paid matches."})
            return
        tiers = self.matches["placement_rewards"]
        items = dict(tiers[min(place, len(tiers)) - 1])
        rare = ""
        if place == 1 and self.game.rng.random() < self.matches["winner_rare_chance"]:
            rare = self._rare_item()
            items = merged(items, {rare: 1})
        total = merged(player.items, items)
        self.game.storage.claim_match(player.id, day, count + 1, total)
        player.items = total
        self.game.send_items(player)
        player.send({"t": "reward", "source": "match", "items": items, "rare": rare, "streak": 0})

    # Leaderboards

    def boards(self) -> list[dict]:
        courses = self.matches["race"]["courses"]
        return [
            {"id": "player_kills", "title": "Player kills", "time": False},
            {"id": "deathmatch_kills", "title": "Deathmatch kills", "time": False},
            {"id": "deathmatch_wins", "title": "Deathmatch wins", "time": False},
            {"id": "race_wins", "title": "Race wins", "time": False},
            *({"id": f"race_time_{c}", "title": f"Best time: {c}", "time": True} for c in sorted(courses)),
        ]

    def leaderboard(self, player: Player, message: dict) -> None:
        wanted = text(message, "board")
        board = next((b for b in self.boards() if b["id"] == wanted), None)
        if board is None:
            raise Refused("no_board", "That leaderboard does not exist.")
        rows = self.game.storage.leaderboard(wanted, ascending=board["time"])
        player.send({"t": "leaderboard", **board, "rows": rows})
