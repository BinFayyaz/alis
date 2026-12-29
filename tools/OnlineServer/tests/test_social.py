# License terms: see repository root LICENSE.
from __future__ import annotations

import unittest

from tests.support import Table


class FriendTests(unittest.TestCase):
    def setUp(self) -> None:
        self.table = Table()
        self.anna = self.table.veteran("Anna")
        self.boris = self.table.veteran("Boris", x=9000)

    def names(self, viewer: str) -> list[str]:
        return [f["name"] for f in self.table.last(viewer, "friends")["friends"]]

    def test_request_accept_remove(self) -> None:
        self.table.do(self.anna, "friend_add", name="boris")
        self.assertEqual(self.table.last("Boris", "friends")["incoming"], ["Anna"])
        self.assertEqual(self.names("Anna"), [])
        self.table.do(self.boris, "friend_reply", name="Anna", accept=True)
        self.assertEqual((self.names("Anna"), self.names("Boris")), (["Boris"], ["Anna"]))
        self.table.do(self.boris, "friend_remove", name="Anna")
        self.assertEqual((self.names("Anna"), self.names("Boris")), ([], []))

    def test_sender_cannot_accept_their_own_request(self) -> None:
        self.table.do(self.anna, "friend_add", name="Boris")
        self.table.do(self.anna, "friend_reply", name="Boris", accept=True)
        self.assertEqual(self.table.error("Anna"), "no_request")
        self.assertFalse(self.table.storage.are_friends(self.anna.id, self.boris.id))

    def test_decline_and_bad_targets(self) -> None:
        self.table.do(self.anna, "friend_add", name="Boris")
        self.table.do(self.boris, "friend_reply", name="Anna", accept=False)
        self.assertEqual(self.table.last("Boris", "friends")["incoming"], [])
        for name, code in (("Nobody", "no_player"), ("Anna", "self")):
            self.table.do(self.anna, "friend_add", name=name)
            self.assertEqual(self.table.error("Anna"), code)

    def test_friends_see_who_is_online(self) -> None:
        self.table.befriend(self.anna, self.boris)
        self.table.game.leave(self.boris, self.table.now)
        self.assertFalse(self.table.last("Anna", "friends")["friends"][0]["online"])
        self.table.join("Boris")
        self.assertTrue(self.table.last("Anna", "friends")["friends"][0]["online"])


class TeleportTests(unittest.TestCase):
    def setUp(self) -> None:
        self.table = Table()
        self.anna = self.table.veteran("Anna")
        self.boris = self.table.veteran("Boris", x=9000, y=400, z=250)
        self.table.befriend(self.anna, self.boris)

    def ask(self) -> None:
        self.table.do(self.anna, "tp_request", name="Boris")

    def answer(self, accept: bool = True) -> None:
        self.table.do(self.boris, "tp_reply", name="Anna", accept=accept)

    def test_only_acceptance_moves_the_player(self) -> None:
        self.ask()
        self.assertEqual(self.table.last("Boris", "tp_request")["from"], "Anna")
        self.assertEqual(self.anna.pos, (0, 0, 0))
        self.answer()
        self.assertEqual(self.anna.pos, (8850, 400, 250))
        self.assertEqual(self.table.last("Anna", "place")["reason"], "teleport")
        self.assertEqual(self.boris.pos, (9000, 400, 250))

    def test_strangers_are_refused(self) -> None:
        clara = self.table.veteran("Clara")
        self.table.do(clara, "tp_request", name="Boris")
        self.assertEqual(self.table.error("Clara"), "not_friends")
        self.assertFalse(self.table.all("Boris", "tp_request"))

    def test_refusal_expiry_and_replay(self) -> None:
        self.ask()
        self.answer(accept=False)
        self.assertEqual(self.table.last("Anna", "tp_closed")["result"], "declined")
        self.answer()
        self.assertEqual(self.table.error("Boris"), "no_request")
        self.ask()
        self.table.pass_time(31)
        self.assertEqual(self.table.last("Anna", "tp_closed")["result"], "expired")
        self.answer()
        self.assertEqual(self.table.error("Boris"), "no_request")
        self.assertEqual(self.anna.pos, (0, 0, 0))

    def test_requester_cannot_accept_for_the_friend(self) -> None:
        self.ask()
        self.table.do(self.anna, "tp_reply", name="Boris", accept=True)
        self.assertEqual(self.table.error("Anna"), "no_request")

    def test_unfriending_closes_the_request(self) -> None:
        self.ask()
        self.table.do(self.boris, "friend_remove", name="Anna")
        self.answer()
        self.assertEqual(self.anna.pos, (0, 0, 0))

    def test_a_fight_blocks_the_escape(self) -> None:
        self.ask()
        clara = self.table.veteran("Clara", x=100)
        self.table.do(clara, "attack", yaw=180)
        self.answer()
        self.assertEqual(self.table.error("Boris"), "in_combat")
        self.assertEqual(self.anna.pos, (0, 0, 0))

    def test_cooldown_and_other_world(self) -> None:
        self.ask()
        self.answer()
        self.ask()
        self.assertEqual(self.table.error("Anna"), "cooldown")
        self.table.game.leave(self.boris, self.table.now)
        self.boris = self.table.join("Boris", world="Manhattan")
        self.table.pass_time(31)
        self.ask()
        self.assertEqual(self.table.error("Anna"), "other_world")
