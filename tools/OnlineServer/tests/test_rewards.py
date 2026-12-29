# License terms: see repository root LICENSE.
from __future__ import annotations

import tempfile
import unittest
from pathlib import Path

from tests.support import Table


class DailyTests(unittest.TestCase):
    def setUp(self) -> None:
        self.table = Table()
        self.anna = self.table.join("Anna")

    def claim(self) -> dict | None:
        self.table.sent["Anna"].clear()
        self.table.do(self.anna, "daily_claim")
        return self.table.last("Anna", "reward")

    def test_once_per_day(self) -> None:
        self.assertEqual(self.table.last("Anna", "daily"), {"t": "daily", "available": True, "streak": 1})
        self.assertEqual(self.claim()["streak"], 1)
        items = dict(self.anna.items)
        self.assertIsNone(self.claim())
        self.assertEqual(self.table.error("Anna"), "daily_claimed")
        self.assertEqual(self.anna.items, items)

    def test_streak_grows_and_breaks(self) -> None:
        self.claim()
        self.table.day += 1
        self.assertEqual(self.claim()["streak"], 2)
        self.table.day += 2
        self.assertEqual(self.claim()["streak"], 1)

    def test_seventh_day_guarantees_a_rare_item(self) -> None:
        for _ in range(6):
            self.claim()
            self.table.day += 1
        reward = self.claim()
        self.assertIn(reward["rare"], self.table.rules["rare_drops"])
        self.assertGreaterEqual(self.anna.items[reward["rare"]], 1)

    def test_rare_drop_rate(self) -> None:
        hits = 0
        for _ in range(2000):
            self.table.day += 2  # always a first-day claim: 7 percent
            hits += bool(self.claim()["rare"])
        self.assertTrue(100 <= hits <= 180, hits)

    def test_rewards_use_known_items(self) -> None:
        rules = self.table.rules
        paid = [rules["starter_items"], rules["rare_drops"],
                *rules["daily"]["streak_rewards"], *rules["minigames"]["placement_rewards"]]
        self.assertLessEqual({item for group in paid for item in group}, set(rules["items"]))

    def test_unknown_leaderboard(self) -> None:
        self.table.do(self.anna, "leaderboard", board="accounts")
        self.assertEqual(self.table.error("Anna"), "no_board")


class RestartTests(unittest.TestCase):
    def test_everything_survives_a_restart(self) -> None:
        with tempfile.TemporaryDirectory() as folder:
            path = str(Path(folder) / "online.sqlite3")
            first = Table(path)
            anna, boris = first.join("Anna"), first.join("Boris")
            first.befriend(anna, boris)
            first.do(anna, "daily_claim")
            first.storage.add_score("race_wins", anna.id)
            items = dict(anna.items)
            first.storage.close()  # no clean leave, as in a crash

            second = Table(path)
            second.tokens = first.tokens
            anna = second.join("Anna")
            self.assertEqual(anna.items, items)
            self.assertEqual(second.last("Anna", "daily"), {"t": "daily", "available": False, "streak": 1})
            self.assertEqual(second.last("Anna", "friends")["friends"][0]["name"], "Boris")
            second.do(anna, "leaderboard", board="race_wins")
            self.assertEqual(second.last("Anna", "leaderboard")["rows"],
                             [{"rank": 1, "name": "Anna", "value": 1}])
            second.do(anna, "daily_claim")
            self.assertEqual(second.error("Anna"), "daily_claimed")
            second.storage.close()


class CatalogTests(unittest.TestCase):
    def test_catalog_matches_the_game(self) -> None:
        """Every item id exists as a droppable item definition in the game."""
        import json

        content = Path(__file__).resolve().parents[3] / "Plugins/Resources/ProjectObject/Content"
        if not content.is_dir():
            self.skipTest("game content is not part of this checkout")
        found = {}
        for path in content.rglob("*.json"):
            data = json.loads(path.read_text(encoding="utf-8"))
            if isinstance(data, dict) and "item" in data.get("sections", {}):
                found[data["id"]] = data["sections"]["item"]
        for item, rules in Table().rules["items"].items():
            self.assertIn(item, found)
            self.assertTrue(found[item]["canBeDropped"], item)
            heal = found[item].get("magnitudes", {}).get("SetByCaller.Condition", 0)
            self.assertEqual(rules.get("heal", 0), heal, item)
