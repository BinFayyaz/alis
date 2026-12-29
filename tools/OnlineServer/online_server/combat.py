# License terms: see repository root LICENSE.
"""Health, attacks, death, loot and the item changes a client may report."""

from __future__ import annotations

import itertools
import math
from dataclasses import dataclass
from typing import TYPE_CHECKING

from .common import Refused, flat_distance, number, text

if TYPE_CHECKING:
    from .game import Game, Player


@dataclass
class LootBag:
    id: int
    world: str
    pos: tuple[float, float, float]
    owner: str
    items: dict[str, int]
    expires: float


def merged(a: dict[str, int], b: dict[str, int]) -> dict[str, int]:
    return {item: a.get(item, 0) + b.get(item, 0) for item in {**a, **b}}


class Combat:
    def __init__(self, game: Game) -> None:
        self.game = game
        self.rules = game.rules["combat"]
        self.catalog = game.rules["items"]
        self.bags: dict[int, LootBag] = {}
        self.bag_ids = itertools.count(1)
        self.ranked_kills: dict[tuple[int, int], float] = {}
        self.last_tick = 0.0

    def routes(self) -> dict:
        return {
            "attack": self.attack,
            "hurt": self.hurt,
            "use_item": self.use_item,
            "items_changed": self.items_changed,
            "loot": self.loot,
        }

    def greet(self, player: Player) -> None:
        for bag in self.bags.values():
            if bag.world == player.world:
                player.send(self._bag_message(bag))

    def leave(self, player: Player) -> None:
        """Quitting mid-fight counts as a death, otherwise it would save the loot."""
        if not player.dead and self.in_combat(player):
            self._die(player, self.game.players.get(player.last_attacker))
        if player.dead:
            self._revive(player)

    def in_combat(self, player: Player) -> bool:
        return self.game.now - player.last_pvp < self.rules["combat_seconds"]

    # Damage

    def attack(self, player: Player, message: dict) -> None:
        yaw = number(message, "yaw")
        now = self.game.now
        if player.dead or now < player.next_attack or self.game.minigames.frozen(player):
            return
        player.next_attack = now + self.rules["attack_cooldown"]
        player.protected_until = 0.0

        damage = self.game.minigames.fixed_damage(player)
        if damage is None:
            weapon = text(message, "weapon") if message.get("weapon") else ""
            held = weapon if player.items.get(weapon) else ""
            damage = self.catalog.get(held, {}).get("damage", self.rules["fist_damage"])

        best, best_distance = None, self.rules["attack_range"]
        for other in self.game.in_world(player.world):
            if other is player or not self._can_hurt(player, other):
                continue
            distance = flat_distance(player.pos, other.pos)
            if distance > best_distance or abs(player.pos[2] - other.pos[2]) > self.rules["attack_height"]:
                continue
            bearing = math.degrees(math.atan2(other.pos[1] - player.pos[1], other.pos[0] - player.pos[0]))
            off_aim = abs((bearing - yaw + 180) % 360 - 180)
            if distance > 1 and off_aim > self.rules["attack_half_angle"]:
                continue
            best, best_distance = other, distance

        swing = {"t": "attack", "id": player.id}
        if best is not None:
            swing |= {"target": best.id, "damage": damage}
        for viewer in self.game.players.values():
            if viewer is player or player.id in viewer.visible:
                viewer.send(swing)
        if best is None:
            return
        best.last_pvp = player.last_pvp = now
        best.last_attacker = player.id
        self._damage(best, damage, player)

    def _can_hurt(self, attacker: Player, target: Player) -> bool:
        if target.dead or self.game.now < target.protected_until or attacker.arena is not target.arena:
            return False
        if attacker.arena:
            return attacker.arena.allows_damage()
        return not self.game.storage.are_friends(attacker.id, target.id)

    def hurt(self, player: Player, message: dict) -> None:
        """Damage the game world did: falls, bleeding, hunger, hazards."""
        amount = number(message, "amount", 1000)
        if amount > 0 and not player.dead:
            self._damage(player, amount, None)

    def _damage(self, target: Player, amount: float, attacker: Player | None) -> None:
        target.last_damage = self.game.now
        self.set_health(target, target.health - amount)
        if target.health <= 0:
            self._die(target, attacker)

    def set_health(self, player: Player, health: float) -> None:
        player.health = max(0.0, min(float(self.rules["max_health"]), health))
        player.changed_tick = max(player.changed_tick, self.game.tick_number + 1)
        player.send({"t": "health", "health": player.health})

    def _die(self, victim: Player, killer: Player | None) -> None:
        now = self.game.now
        victim.dead = True
        victim.last_pvp = -math.inf
        delay = victim.arena.respawn_seconds() if victim.arena else self.rules["respawn_seconds"]
        victim.respawn_at = now + delay
        note = {
            "t": "death", "id": victim.id, "victim": victim.name,
            "killer": killer.name if killer else "", "respawn_in": delay,
        }
        for viewer in self.game.players.values():
            if viewer is victim or viewer is killer or victim.id in viewer.visible:
                viewer.send(note)
        if victim.arena:
            victim.arena.killed(victim, killer)
            return
        self._drop_items(victim)
        # Repeat kills of one victim do not count, so friends cannot trade score.
        if killer and now >= self.ranked_kills.get((killer.id, victim.id), 0.0):
            self.ranked_kills[(killer.id, victim.id)] = now + self.rules["ranked_kill_cooldown"]
            self.game.storage.add_score("player_kills", killer.id)

    def _revive(self, player: Player) -> None:
        player.dead = False
        player.protected_until = self.game.now + self.rules["spawn_protection"]
        if player.arena:
            pos, yaw = player.arena.respawn_place(player)
            player.protected_until = self.game.now + 1.5
        else:
            pos, yaw = player.spawn, player.yaw
        self.set_health(player, self.rules["max_health"])
        self.game.place(player, pos, yaw, "respawn", grounding=player.arena is not None)

    def restore(self, player: Player) -> None:
        """Full health for entering or leaving a minigame."""
        player.dead = False
        player.last_pvp = -math.inf
        self.set_health(player, self.rules["max_health"])

    def tick(self) -> None:
        now = self.game.now
        elapsed, self.last_tick = now - self.last_tick, now
        for player in self.game.players.values():
            if player.dead:
                if now >= player.respawn_at:
                    self._revive(player)
            elif player.health < self.rules["max_health"] and not player.arena:
                if now - player.last_damage >= self.rules["regen_delay"]:
                    before = player.health
                    player.health = min(self.rules["max_health"], before + elapsed * self.rules["regen_per_second"])
                    if int(before) != int(player.health):
                        self.set_health(player, player.health)
        for bag in [b for b in self.bags.values() if now >= b.expires]:
            self._remove_bag(bag)
        if self.ranked_kills and self.game.tick_number % 1000 == 0:
            self.ranked_kills = {k: until for k, until in self.ranked_kills.items() if until > now}

    # Loot

    def _bag_message(self, bag: LootBag) -> dict:
        x, y, z = bag.pos
        return {"t": "bag", "id": bag.id, "x": x, "y": y, "z": z, "owner": bag.owner, "items": bag.items}

    def _to_world(self, world: str, message: dict) -> None:
        for player in self.game.in_world(world):
            player.send(message)

    def _drop_items(self, victim: Player) -> None:
        if not victim.items:
            return
        bag = LootBag(
            next(self.bag_ids), victim.world, victim.pos, victim.name, victim.items,
            self.game.now + self.rules["loot_seconds"],
        )
        self.game.set_items(victim, {})
        self.bags[bag.id] = bag
        self._to_world(bag.world, self._bag_message(bag))

    def _remove_bag(self, bag: LootBag) -> None:
        del self.bags[bag.id]
        self._to_world(bag.world, {"t": "bag_gone", "id": bag.id})

    def loot(self, player: Player, message: dict) -> None:
        bag = self.bags.get(int(number(message, "bag")))
        if bag is None or bag.world != player.world:
            raise Refused("loot_gone", "That loot is already gone.")
        if player.dead or player.arena:
            raise Refused("cannot_loot", "You cannot loot right now.")
        height = abs(player.pos[2] - bag.pos[2])
        if flat_distance(player.pos, bag.pos) > self.rules["loot_range"] or height > self.rules["loot_range"]:
            raise Refused("too_far", "Move closer to the loot.")
        space = self.game.rules["inventory"]["carry_limit"] - sum(player.items.values())
        if space <= 0:
            raise Refused("inventory_full", "You cannot carry more.")
        taken: dict[str, int] = {}
        for item, quantity in list(bag.items.items()):
            amount = min(quantity, space)
            if amount <= 0:
                break
            space -= amount
            taken[item] = amount
            bag.items[item] -= amount
            if not bag.items[item]:
                del bag.items[item]
        self.game.set_items(player, merged(player.items, taken))
        player.send({"t": "looted", "owner": bag.owner, "items": taken})
        if bag.items:
            self._to_world(bag.world, self._bag_message(bag))
        else:
            self._remove_bag(bag)

    # Item changes made in the game

    def use_item(self, player: Player, message: dict) -> None:
        item = text(message, "item")
        player.item_report = int(number(message, "n"))
        if player.dead or not player.items.get(item):
            self.game.send_items(player)
            raise Refused("no_item", "You do not have that item.")
        items = dict(player.items)
        items[item] -= 1
        if not items[item]:
            del items[item]
        self.game.set_items(player, items)
        heal = self.catalog[item].get("heal", 0)
        if heal:
            self.set_health(player, player.health + heal)

    def items_changed(self, player: Player, message: dict) -> None:
        """Pickups and drops in the player's own world.

        World pickups are not simulated here, so gains are trusted only within
        a rate limit. A refused report returns the server's list to the client.
        """
        gained = self._quantities(message, "gained")
        lost = self._quantities(message, "lost")
        player.item_report = int(number(message, "n"))
        if player.dead:
            self.game.send_items(player)
            return
        items = dict(player.items)
        for item, quantity in lost.items():
            remaining = items.get(item, 0) - quantity
            if remaining > 0:
                items[item] = remaining
            else:
                items.pop(item, None)

        limits = self.game.rules["inventory"]
        now = self.game.now
        rare = sum(q for item, q in gained.items() if self.catalog[item].get("rare"))
        total = sum(gained.values())
        player.world_gains = [entry for entry in player.world_gains if now - entry[0] < 3600]
        recent = sum(q for at, q, is_rare in player.world_gains if not is_rare and now - at < 60)
        recent_rare = sum(q for _, q, is_rare in player.world_gains if is_rare)
        allowed = (
            recent + total <= limits["world_gains_per_minute"]
            and recent_rare + rare <= limits["rare_world_gains_per_hour"]
            and sum(items.values()) + total <= limits["carry_limit"]
        )
        if gained and allowed:
            items = merged(items, gained)
            player.world_gains.append((now, total, False))
            if rare:
                player.world_gains.append((now, rare, True))
        self.game.set_items(player, items)
        if gained and not allowed:
            raise Refused("pickup_refused", "You cannot carry or collect that right now.")

    def _quantities(self, message: dict, key: str) -> dict[str, int]:
        value = message.get(key, {})
        if not isinstance(value, dict) or len(value) > 50:
            raise Refused("bad_message", f"'{key}' must be a list of items.")
        for item, quantity in value.items():
            if item not in self.catalog or type(quantity) is not int or not 0 < quantity <= 1000:
                raise Refused("bad_message", "Unknown item or quantity.")
        return value
