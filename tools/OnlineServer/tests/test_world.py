# License terms: see repository root LICENSE.
from __future__ import annotations

import unittest

from online_server.common import Refused
from tests.support import Table


class MovementTests(unittest.TestCase):
    def setUp(self) -> None:
        self.table = Table()
        self.anna = self.table.join("Anna")
        self.boris = self.table.join("Boris", x=500)

    def test_other_player_receives_movement(self) -> None:
        self.table.pass_time(0.1)
        self.table.move(self.anna, 100, 20)
        self.table.pass_time(0.05)
        row = self.table.last("Boris", "state")["p"][0]
        self.assertEqual(row[:3], [self.anna.id, 100, 20])

    def test_idle_players_send_nothing(self) -> None:
        self.table.pass_time(0.1)
        before = len(self.table.sent["Boris"])
        self.table.pass_time(1)
        self.assertEqual(len(self.table.sent["Boris"]), before)

    def test_impossible_jump_is_refused(self) -> None:
        self.table.pass_time(1)
        self.table.move(self.anna, 50000, 0)
        self.assertEqual(self.anna.pos, (0, 0, 0))
        place = self.table.last("Anna", "place")
        self.assertEqual((place["reason"], place["x"], place["e"]), ("move_refused", 0, self.anna.epoch))

    def test_steady_overspeed_is_refused(self) -> None:
        for step in range(1, 100):
            self.table.pass_time(0.05)
            self.table.move(self.anna, step * 120, 0)  # 24 m/s, twice the limit
        self.assertTrue(self.table.all("Anna", "place"))
        self.assertLess(self.anna.pos[0], 99 * 120)

    def test_running_is_never_refused(self) -> None:
        for step in range(1, 200):
            self.table.pass_time(0.05)
            self.table.move(self.anna, step * 40, 0)
        self.assertEqual(self.anna.pos[0], 199 * 40)
        self.assertFalse(self.table.all("Anna", "place"))

    def test_moves_sent_before_a_teleport_are_ignored(self) -> None:
        old = self.anna.epoch
        self.table.game.place(self.anna, (900, 0, 0), 0, "teleport")
        self.table.move(self.anna, 10, 0, epoch=old)
        self.assertEqual(self.anna.pos, (900, 0, 0))

    def test_reconnecting_keeps_the_saved_position(self) -> None:
        self.table.walk(self.anna, 1000, 0)
        self.table.game.leave(self.anna, self.table.now)
        anna = self.table.join("Anna", x=90000)
        self.assertEqual(anna.pos[0], 1000)
        self.assertEqual(self.table.last("Anna", "place")["reason"], "resume")

    def test_far_and_other_world_players_are_not_sent(self) -> None:
        self.table.join("Clara", x=100000)
        self.table.join("Denis", world="Manhattan")
        self.table.pass_time(0.1)
        self.assertFalse(self.table.all("Clara", "player"))
        self.assertFalse(self.table.all("Denis", "player"))
        self.assertEqual([m["name"] for m in self.table.all("Anna", "player")], ["Boris"])

    def test_leaving_removes_the_player_for_others(self) -> None:
        self.table.pass_time(0.1)
        self.table.game.leave(self.boris, self.table.now)
        self.assertEqual(self.table.last("Anna", "gone")["id"], self.boris.id)

    def test_bad_values_are_refused_without_effect(self) -> None:
        for bad in ("5", None, True, 10**400, 1e300, float("nan")):
            self.table.do(self.anna, "move", e=self.anna.epoch, x=bad, y=0, z=0, yaw=0, vx=0, vy=0, vz=0)
            self.assertEqual(self.table.error("Anna"), "bad_message", bad)
        self.table.do(self.anna, "friend_add", name="\ud800")
        self.assertEqual(self.table.error("Anna"), "bad_message")
        self.table.do(self.anna, "no_such_request")
        self.assertEqual(self.table.error("Anna"), "bad_message")
        self.assertEqual(self.anna.pos, (0, 0, 0))


class AccountTests(unittest.TestCase):
    def test_names_are_unique_and_checked(self) -> None:
        table = Table()
        table.join("Anna")
        for name, code in (("anna", "name_taken"), ("a", "bad_name"), ("<b>hi</b>", "bad_name")):
            with self.assertRaises(Refused) as caught:
                table.join(name)
            self.assertEqual(caught.exception.code, code)

    def test_unknown_token_is_refused(self) -> None:
        table = Table()
        table.tokens["Anna"] = "forged"
        with self.assertRaises(Refused) as caught:
            table.join("Anna")
        self.assertEqual(caught.exception.code, "bad_token")

    def test_token_is_not_stored(self) -> None:
        table = Table()
        table.join("Anna")
        dump = "\n".join(table.storage.db.iterdump())
        self.assertNotIn(table.tokens["Anna"], dump)

    def test_second_sign_in_replaces_the_first(self) -> None:
        table = Table()
        first = table.join("Anna")
        second = table.join("Anna")
        self.assertIsNot(first, second)
        self.assertEqual(list(table.game.players.values()), [second])

    def test_full_server(self) -> None:
        table = Table()
        table.rules["max_players"] = 1
        table.join("Anna")
        with self.assertRaises(Refused) as caught:
            table.join("Boris")
        self.assertEqual(caught.exception.code, "server_full")
        self.assertIsNone(table.storage.find("Boris"))
