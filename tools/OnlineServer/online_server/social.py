# License terms: see repository root LICENSE.
"""Friends and teleport requests."""

from __future__ import annotations

import math
from typing import TYPE_CHECKING

from .common import Refused, text

if TYPE_CHECKING:
    from .game import Game, Player


class Social:
    def __init__(self, game: Game) -> None:
        self.game = game
        self.rules = game.rules["social"]
        self.requests: dict[tuple[int, int], float] = {}  # (from, to) -> expiry
        self.cooldowns: dict[int, float] = {}

    def routes(self) -> dict:
        return {
            "friends": lambda player, message: self.send_list(player),
            "friend_add": self.add,
            "friend_reply": self.reply,
            "friend_remove": self.remove,
            "tp_request": self.request_teleport,
            "tp_reply": self.reply_teleport,
        }

    def greet(self, player: Player) -> None:
        self.send_list(player)
        self.presence(player.id)

    def leave(self, player: Player) -> None:
        for sender, receiver in [key for key in self.requests if player.id in key]:
            self._cancel(sender, receiver, "left")

    def presence(self, account: int) -> None:
        """Refresh the lists of friends who are online."""
        for row in self.game.storage.friend_rows(account):
            friend = self.game.players.get(row["id"])
            if friend and row["accepted"]:
                self.send_list(friend)

    def send_list(self, player: Player) -> None:
        friends, incoming = [], []
        for row in self.game.storage.friend_rows(player.id):
            if row["accepted"]:
                online = self.game.players.get(row["id"])
                friends.append({
                    "name": row["name"],
                    "online": online is not None,
                    "same_world": online is not None and online.world == player.world,
                })
            else:
                incoming.append(row["name"])
        player.send({"t": "friends", "friends": friends, "incoming": incoming})

    # Friends

    def _account(self, player: Player, message: dict) -> tuple[int, str]:
        row = self.game.storage.find(text(message, "name"))
        if row is None:
            raise Refused("no_player", "No player has that name.")
        if row["id"] == player.id:
            raise Refused("self", "That is you.")
        return row["id"], row["name"]

    def _refresh(self, player: Player, other: int) -> None:
        self.send_list(player)
        if other in self.game.players:
            self.send_list(self.game.players[other])

    def add(self, player: Player, message: dict) -> None:
        other, name = self._account(player, message)
        store = self.game.storage
        if store.are_friends(player.id, other):
            raise Refused("already_friends", f"{name} is already your friend.")
        if store.friend_count(player.id) >= self.rules["max_friends"]:
            raise Refused("friends_full", "Your friends list is full.")
        if store.has_requested(other, player.id):
            store.accept_friend(player.id, other)
        else:
            store.request_friend(player.id, other)
            player.send({"t": "notice", "text": f"Friend request sent to {name}."})
        self._refresh(player, other)

    def reply(self, player: Player, message: dict) -> None:
        other, name = self._account(player, message)
        store = self.game.storage
        if not store.has_requested(other, player.id):
            raise Refused("no_request", f"{name} has no open friend request.")
        if message.get("accept") is True:
            store.accept_friend(player.id, other)
        else:
            store.remove_friend(player.id, other)
        self._refresh(player, other)

    def remove(self, player: Player, message: dict) -> None:
        other, _ = self._account(player, message)
        self.game.storage.remove_friend(player.id, other)
        self._cancel(player.id, other, "not_friends")
        self._cancel(other, player.id, "not_friends")
        self._refresh(player, other)

    # Teleport

    def _friend_online(self, player: Player, message: dict) -> Player:
        other, name = self._account(player, message)
        if not self.game.storage.are_friends(player.id, other):
            raise Refused("not_friends", f"{name} is not your friend.")
        friend = self.game.players.get(other)
        if friend is None:
            raise Refused("offline", f"{name} is not online.")
        return friend

    def _check_travel(self, traveller: Player, host: Player) -> None:
        if traveller.world != host.world:
            raise Refused("other_world", "You are in different worlds.")
        for person in (traveller, host):
            if person.dead or person.arena:
                raise Refused("busy", f"{person.name} is dead or in a minigame.")
            if self.game.combat.in_combat(person):
                raise Refused("in_combat", f"{person.name} is in a fight.")

    def request_teleport(self, player: Player, message: dict) -> None:
        friend = self._friend_online(player, message)
        self._check_travel(player, friend)
        now = self.game.now
        if now < self.cooldowns.get(player.id, 0.0):
            raise Refused("cooldown", "Wait before you teleport again.")
        if (player.id, friend.id) in self.requests:
            raise Refused("pending", f"{friend.name} has not answered yet.")
        seconds = self.rules["teleport_request_seconds"]
        self.requests[(player.id, friend.id)] = now + seconds
        friend.send({"t": "tp_request", "from": player.name, "seconds": seconds})
        player.send({"t": "notice", "text": f"Asked {friend.name} to accept your teleport."})

    def reply_teleport(self, player: Player, message: dict) -> None:
        traveller = self._friend_online(player, message)
        if (traveller.id, player.id) not in self.requests:
            raise Refused("no_request", "That teleport request is no longer open.")
        if message.get("accept") is not True:
            self._cancel(traveller.id, player.id, "declined")
            return
        # Either side may have started a fight since the request.
        self._check_travel(traveller, player)
        del self.requests[(traveller.id, player.id)]
        self.cooldowns[traveller.id] = self.game.now + self.rules["teleport_cooldown"]
        behind = math.radians(player.yaw + 180)
        pos = (player.pos[0] + 150 * math.cos(behind), player.pos[1] + 150 * math.sin(behind), player.pos[2])
        self.game.place(traveller, pos, player.yaw, "teleport", grounding=True)
        for person, friend in ((traveller, player), (player, traveller)):
            person.send({"t": "tp_closed", "name": friend.name, "result": "accepted"})

    def _cancel(self, sender: int, receiver: int, result: str) -> None:
        if self.requests.pop((sender, receiver), None) is None:
            return
        people = self.game.players.get(sender), self.game.players.get(receiver)
        if all(people):
            people[0].send({"t": "tp_closed", "name": people[1].name, "result": result})
            people[1].send({"t": "tp_closed", "name": people[0].name, "result": result})

    def tick(self) -> None:
        now = self.game.now
        for sender, receiver in [key for key, expiry in self.requests.items() if now >= expiry]:
            self._cancel(sender, receiver, "expired")
