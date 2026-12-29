# License terms: see repository root LICENSE.
from __future__ import annotations

import unittest

from tests.support import Table


class CombatTests(unittest.TestCase):
    def setUp(self) -> None:
        self.table = Table()
        self.anna = self.table.veteran("Anna")
        self.boris = self.table.veteran("Boris", x=150)

    def hit(self, attacker, times: int = 1, yaw: float = 0, **fields) -> None:
        for _ in range(times):
            self.table.do(attacker, "attack", yaw=yaw, **fields)
            self.table.pass_time(0.65)

    def test_hit_lowers_health(self) -> None:
        self.hit(self.anna)
        self.assertEqual(self.boris.health, 90)
        self.assertEqual(self.table.last("Boris", "health")["health"], 90)

    def test_aim_range_and_cooldown(self) -> None:
        self.hit(self.anna, yaw=180)
        self.assertEqual(self.boris.health, 100)
        self.table.do(self.anna, "attack", yaw=0)
        self.table.do(self.anna, "attack", yaw=0)
        self.assertEqual(self.boris.health, 90)
        self.boris.pos = (1000, 0, 0)
        self.table.pass_time(1)
        self.hit(self.anna)
        self.assertEqual(self.boris.health, 90)

    def test_weapon_counts_only_when_owned(self) -> None:
        self.hit(self.anna, weapon="Crowbar")
        self.assertEqual(self.boris.health, 90)
        self.table.game.set_items(self.anna, {"Crowbar": 1})
        self.hit(self.anna, weapon="Crowbar")
        self.assertEqual(self.boris.health, 65)

    def test_kill_loot_once_and_respawn(self) -> None:
        clara = self.table.veteran("Clara", x=150, y=100)
        self.table.game.set_items(self.boris, {"Medkit": 2, "Crowbar": 1})
        before = self.anna.items["BreadSlice"]
        self.hit(self.anna, 10)
        self.assertTrue(self.boris.dead)
        self.assertEqual(self.boris.items, {})
        self.assertEqual(self.table.last("Anna", "death")["killer"], "Anna")
        bag = self.table.last("Anna", "bag")
        self.assertEqual(bag["items"], {"Medkit": 2, "Crowbar": 1})

        self.table.do(self.anna, "loot", bag=bag["id"])
        self.table.do(clara, "loot", bag=bag["id"])
        self.assertEqual(self.table.error("Clara"), "loot_gone")
        self.assertEqual((self.anna.items["Medkit"], self.anna.items["Crowbar"]), (2, 1))
        self.assertEqual(self.anna.items["BreadSlice"], before)
        self.assertNotIn("Medkit", clara.items)
        self.assertEqual(self.table.storage.items(self.anna.id), self.anna.items)
        self.assertEqual(self.table.storage.items(self.boris.id), {})

        self.table.pass_time(6)
        self.assertFalse(self.boris.dead)
        self.assertEqual((self.boris.health, self.boris.pos), (100, self.boris.spawn))

    def test_loot_needs_reach_and_space(self) -> None:
        self.table.do(self.boris, "hurt", amount=100)
        bag = self.table.last("Anna", "bag")
        clara = self.table.veteran("Clara", x=5000)
        self.table.do(clara, "loot", bag=bag["id"])
        self.assertEqual(self.table.error("Clara"), "too_far")
        limit = self.table.rules["inventory"]["carry_limit"]
        self.table.game.set_items(self.anna, {"Cigarette": limit - 1})
        self.table.do(self.anna, "loot", bag=bag["id"])
        self.assertEqual(sum(self.anna.items.values()), limit)
        self.assertEqual(sum(self.table.last("Anna", "bag")["items"].values()), 2)

    def test_the_dead_cannot_act(self) -> None:
        self.table.do(self.boris, "hurt", amount=100)
        self.hit(self.boris, yaw=180)
        self.table.move(self.boris, 160, 0)
        self.assertEqual((self.anna.health, self.boris.pos[0]), (100, 150))

    def test_quitting_a_fight_drops_loot(self) -> None:
        self.hit(self.anna)
        self.table.game.leave(self.boris, self.table.now)
        self.assertEqual(self.table.last("Anna", "bag")["owner"], "Boris")
        boris = self.table.join("Boris")
        self.assertEqual((boris.items, boris.health, boris.dead), ({}, 100, False))

    def test_friends_cannot_hurt_each_other(self) -> None:
        self.table.befriend(self.anna, self.boris)
        self.hit(self.anna)
        self.assertEqual(self.boris.health, 100)

    def test_waiting_in_a_lobby_gives_no_protection(self) -> None:
        self.table.do(self.boris, "match_create", kind="deathmatch")
        self.hit(self.anna, 10)
        self.assertTrue(self.boris.dead)
        self.assertTrue(self.table.all("Anna", "bag"))

    def test_repeat_kills_rank_once(self) -> None:
        for _ in range(2):
            self.boris.dead, self.boris.health, self.boris.protected_until = False, 10, 0
            self.boris.pos = (150, 0, 0)
            self.hit(self.anna)
        self.assertEqual(self.table.storage.leaderboard("player_kills", False)[0]["value"], 1)

    def test_healing_items_and_regeneration(self) -> None:
        self.table.game.set_items(self.anna, {"Medkit": 1})
        self.table.do(self.anna, "hurt", amount=50)
        self.table.do(self.anna, "use_item", n=1, item="Medkit")
        self.assertEqual((self.anna.health, self.anna.items), (65, {}))
        self.table.do(self.anna, "use_item", n=1, item="Medkit")
        self.assertEqual(self.table.error("Anna"), "no_item")
        self.table.pass_time(20)
        self.assertGreater(self.anna.health, 68)

    def test_pickups_are_limited(self) -> None:
        self.table.do(self.anna, "items_changed", n=2, gained={"Mushrooms": 3}, lost={"BreadSlice": 1})
        self.assertEqual((self.anna.items["Mushrooms"], self.anna.items["BreadSlice"]), (3, 1))
        self.assertEqual(self.table.last("Anna", "items")["ack"], 2)
        self.table.do(self.anna, "items_changed", n=2, gained={"Crowbar": 4}, lost={})
        self.assertEqual(self.table.error("Anna"), "pickup_refused")
        self.table.do(self.anna, "items_changed", n=2, gained={"Mushrooms": 38}, lost={})
        self.assertEqual(self.table.error("Anna"), "pickup_refused")
        for bad in ({"Gold": 1}, {"Medkit": -1}, {"Medkit": 1.5}, ["Medkit"]):
            self.table.do(self.anna, "items_changed", n=2, gained=bad, lost={})
            self.assertEqual(self.table.error("Anna"), "bad_message")
        self.assertNotIn("Crowbar", self.anna.items)
