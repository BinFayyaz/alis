# License terms: see repository root LICENSE.
from __future__ import annotations

import unittest

from tests.support import Table


class MinigameCase(unittest.TestCase):
    def setUp(self) -> None:
        self.table = Table()
        self.anna = self.table.veteran("Anna", x=100)
        self.boris = self.table.veteran("Boris", x=300)

    def begin(self, kind: str, *guests, **fields) -> None:
        self.table.do(self.anna, "match_create", kind=kind, **fields)
        self.match = self.anna.match
        for guest in guests:
            self.table.do(guest, "match_join", id=self.match.id)
        self.table.do(self.anna, "match_start")
        self.table.pass_time(10.1)
        self.assertEqual(self.match.phase, "running")

    def board(self, name: str, ascending: bool = False) -> list[tuple[str, int]]:
        return [(r["name"], r["value"]) for r in self.table.storage.leaderboard(name, ascending)]


class RaceTests(MinigameCase):
    def run_course(self, player, points=None) -> None:
        for x, y, _ in points or self.match.checkpoints:
            self.table.walk(player, x, y)

    def test_ranking_rewards_and_leaderboard(self) -> None:
        self.begin("race", self.boris, course="sprint")
        before = dict(self.anna.items)
        self.run_course(self.anna)
        self.assertEqual(self.table.last("Boris", "checkpoint")["passed"], 4)
        self.run_course(self.boris)
        self.table.pass_time(0.1)
        results = self.table.last("Anna", "match_over")["results"]
        self.assertEqual([(r["place"], r["name"]) for r in results], [(1, "Anna"), (2, "Boris")])
        self.assertLess(results[0]["ms"], results[1]["ms"])
        self.assertEqual(self.board("race_time_sprint", True),
                         [("Anna", results[0]["ms"]), ("Boris", results[1]["ms"])])
        self.assertEqual(self.board("race_wins"), [("Anna", 1)])
        self.assertEqual(self.anna.items["Medkit"], before.get("Medkit", 0) + 1)
        self.assertEqual(self.boris.items["BraisedBeans"], 1)
        self.assertEqual((self.anna.pos[0], self.boris.pos[0]), (100, 300))
        self.assertIsNone(self.anna.match)

    def test_checkpoints_count_only_in_order(self) -> None:
        self.begin("race", self.boris, course="sprint")
        first, *_, last = self.match.checkpoints
        self.table.walk(self.anna, first[0], first[1] + 5000)
        self.table.walk(self.anna, last[0], last[1])
        self.assertFalse(self.table.all("Anna", "checkpoint"))

    def test_solo_run_ranks_but_does_not_pay(self) -> None:
        self.begin("race", course="circuit")
        self.run_course(self.anna)
        self.table.pass_time(0.1)
        self.assertEqual(len(self.board("race_time_circuit", True)), 1)
        self.assertEqual(self.board("race_wins"), [])
        self.assertFalse(self.table.all("Anna", "reward"))

    def test_slower_time_does_not_replace_the_best(self) -> None:
        self.table.storage.best_time("race_time_sprint", self.anna.id, 5000)
        self.table.storage.best_time("race_time_sprint", self.anna.id, 9000)
        self.assertEqual(self.board("race_time_sprint", True), [("Anna", 5000)])

    def test_nobody_starts_early(self) -> None:
        self.table.do(self.anna, "match_create", kind="race", course="sprint")
        self.table.do(self.anna, "match_start")
        start = self.anna.pos
        self.table.pass_time(5)
        self.table.move(self.anna, 1000, 0)
        self.assertEqual(self.anna.pos, start)

    def test_unfinished_race_ends_after_the_grace_period(self) -> None:
        self.begin("race", self.boris, course="sprint")
        self.run_course(self.anna)
        self.table.pass_time(61)
        results = self.table.last("Boris", "match_over")["results"]
        self.assertEqual([(r["place"], r["name"]) for r in results], [(1, "Anna"), (0, "Boris")])

    def test_paid_matches_have_a_daily_limit(self) -> None:
        self.table.storage.claim_match(self.anna.id, self.table.day, 10, self.anna.items)
        self.begin("race", self.boris, course="sprint")
        self.run_course(self.anna)
        self.run_course(self.boris)
        self.table.pass_time(0.1)
        self.assertFalse(self.table.all("Anna", "reward"))
        self.assertTrue(self.table.all("Boris", "reward"))


class DeathmatchTests(MinigameCase):
    def kill(self, attacker, victim) -> None:
        attacker.pos, victim.pos = (0, 0, 0), (100, 0, 0)
        attacker.dead = victim.dead = False
        victim.health, victim.protected_until = 25, 0
        self.table.pass_time(0.65)
        self.table.do(attacker, "attack", yaw=0)

    def test_full_match(self) -> None:
        self.table.game.set_items(self.boris, {"Crowbar": 1})
        self.begin("deathmatch", self.boris)
        self.kill(self.boris, self.anna)
        for _ in range(10):
            self.kill(self.anna, self.boris)
        self.table.pass_time(0.1)
        results = self.table.last("Boris", "match_over")["results"]
        self.assertEqual(results, [
            {"place": 1, "name": "Anna", "kills": 10, "deaths": 1},
            {"place": 2, "name": "Boris", "kills": 1, "deaths": 10},
        ])
        self.assertEqual(self.board("deathmatch_wins"), [("Anna", 1)])
        self.assertEqual(self.board("deathmatch_kills"), [("Anna", 10), ("Boris", 1)])
        self.assertEqual(self.board("player_kills"), [])
        self.assertEqual(self.boris.items["Crowbar"], 1)
        self.assertFalse(self.table.game.combat.bags)
        self.assertTrue(self.table.all("Anna", "reward"))
        self.assertEqual((self.anna.pos[0], self.boris.pos[0], self.boris.health), (100, 300, 100))

    def test_respawn_inside_the_arena(self) -> None:
        self.begin("deathmatch", self.boris)
        self.kill(self.anna, self.boris)
        self.table.pass_time(3.1)
        self.assertFalse(self.boris.dead)
        self.assertTrue(self.match.allows_position(self.boris.pos))

    def test_the_arena_has_an_edge(self) -> None:
        self.begin("deathmatch", self.boris)
        for _ in range(60):
            self.table.pass_time(0.1)
            self.table.move(self.anna, self.anna.pos[0] + 100, self.anna.pos[1])
        self.assertTrue(self.match.allows_position(self.anna.pos))
        self.assertEqual(self.table.last("Anna", "place")["reason"], "move_refused")

    def test_outsiders_cannot_interfere(self) -> None:
        self.begin("deathmatch", self.boris)
        clara = self.table.veteran("Clara")
        self.anna.pos, self.anna.protected_until = (100, 0, 0), 0
        self.table.do(clara, "attack", yaw=0)
        self.assertEqual(self.anna.health, 100)

    def test_friends_can_fight_in_an_arena(self) -> None:
        self.table.befriend(self.anna, self.boris)
        self.begin("deathmatch", self.boris)
        self.kill(self.anna, self.boris)
        self.assertTrue(self.boris.dead)

    def test_idle_match_pays_nobody(self) -> None:
        self.begin("deathmatch", self.boris)
        self.table.pass_time(301)
        self.assertTrue(self.table.all("Anna", "match_over"))
        self.assertFalse(self.table.all("Anna", "reward"))
        self.assertEqual(self.board("deathmatch_wins"), [])

    def test_needs_two_players_and_the_host(self) -> None:
        self.table.do(self.anna, "match_create", kind="deathmatch")
        self.table.do(self.anna, "match_start")
        self.assertEqual(self.table.error("Anna"), "need_players")
        self.table.do(self.boris, "match_join", id=self.anna.match.id)
        self.table.do(self.boris, "match_start")
        self.assertEqual(self.table.error("Boris"), "not_host")

    def test_leaving_ends_the_match_and_saves_the_way_back(self) -> None:
        self.begin("deathmatch", self.boris)
        self.table.game.leave(self.boris, self.table.now)
        self.table.pass_time(0.1)
        self.assertIsNone(self.anna.match)
        self.assertEqual(self.table.join("Boris").pos[0], 300)

    def test_host_leaving_closes_the_lobby(self) -> None:
        self.table.do(self.anna, "match_create", kind="deathmatch")
        self.table.do(self.boris, "match_join", id=self.anna.match.id)
        self.table.do(self.anna, "match_leave")
        self.assertIsNone(self.boris.match)
        self.assertEqual(self.table.last("Boris", "matches")["matches"], [])
