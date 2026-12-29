# License terms: see repository root LICENSE.
"""Real WebSocket clients against a real server on a free port."""

from __future__ import annotations

import asyncio
import json
import statistics
import time
import unittest
import urllib.error
import urllib.request
from unittest import mock

from websockets.asyncio.client import connect
from websockets.exceptions import ConnectionClosed

from online_server import server as transport
from online_server.game import Game
from online_server.server import OnlineServer
from online_server.storage import Storage


class Client:
    def __init__(self, socket) -> None:
        self.socket = socket
        self.epoch = 0

    async def send(self, request: str, **fields) -> None:
        await self.socket.send(json.dumps({"t": request, **fields}))

    async def until(self, kind: str, matches=lambda message: True) -> dict:
        async with asyncio.timeout(5):
            while True:
                message = json.loads(await self.socket.recv())
                if message["t"] == "place":
                    self.epoch = message["e"]
                if message["t"] == kind and matches(message):
                    return message

    async def move(self, x: float, y: float = 0) -> None:
        await self.send("move", e=self.epoch, x=x, y=y, z=0, yaw=0, vx=0, vy=0, vz=0)


class ServerTests(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self) -> None:
        self.storage = Storage(":memory:")
        self.server = OnlineServer(Game(self.storage))
        ready = asyncio.get_running_loop().create_future()
        self.task = asyncio.create_task(self.server.run("127.0.0.1", 0, ready=ready))
        self.port = await ready
        self.sockets = []

    async def asyncTearDown(self) -> None:
        for socket in self.sockets:
            await socket.close()
        self.task.cancel()
        await asyncio.gather(self.task, return_exceptions=True)
        self.storage.close()

    async def open(self) -> Client:
        socket = await connect(f"ws://127.0.0.1:{self.port}", compression=None)
        self.sockets.append(socket)
        return Client(socket)

    async def join(self, name: str, x: float = 0, **fields) -> tuple[Client, dict]:
        client = await self.open()
        await client.send("hello", name=name, world="Kazan", x=x, y=0, z=0, yaw=0, **fields)
        return client, await client.until("welcome")

    async def test_movement_reaches_the_other_player_quickly(self) -> None:
        anna, me = await self.join("Anna")
        boris, _ = await self.join("Boris", x=500)
        await boris.until("player")
        delays = []
        for step in range(1, 41):
            sent = time.perf_counter()
            await anna.move(step * 10)
            await boris.until("state", lambda m: any(p[0] == me["id"] and p[1] == step * 10 for p in m["p"]))
            delays.append((time.perf_counter() - sent) * 1000)
            await asyncio.sleep(0.013)
        print(f"\nmovement delay: median {statistics.median(delays):.0f} ms, worst {max(delays):.0f} ms")
        self.assertLess(max(delays), 100)

    async def test_impossible_jump_over_the_wire(self) -> None:
        anna, _ = await self.join("Anna")
        await anna.move(10_000_000)
        place = await anna.until("place")
        self.assertEqual((place["reason"], place["x"]), ("move_refused", 0))

    async def test_kill_and_loot_over_the_wire(self) -> None:
        self.server.game.rules["combat"]["spawn_protection"] = 0
        self.server.game.rules["combat"]["attack_cooldown"] = 0
        anna, _ = await self.join("Anna")
        boris, _ = await self.join("Boris", x=100)
        for _ in range(10):
            await anna.send("attack", yaw=0)
        self.assertEqual((await boris.until("death"))["killer"], "Anna")
        bag = await anna.until("bag")
        await anna.send("loot", bag=bag["id"])
        self.assertEqual((await anna.until("looted"))["items"], bag["items"])

    async def test_token_signs_in_again_and_replaces_the_old_connection(self) -> None:
        old, welcome = await self.join("Anna")
        _, again = await self.join("ignored", token=welcome["token"])
        self.assertEqual((again["id"], again["name"]), (welcome["id"], "Anna"))
        self.assertNotIn("token", again)
        with self.assertRaises(ConnectionClosed) as caught:
            while True:
                await asyncio.wait_for(old.socket.recv(), 5)
        self.assertEqual(caught.exception.rcvd.code, 4001)
        self.assertEqual(len(self.server.game.players), 1)

    async def test_bad_clients_are_closed(self) -> None:
        for raw in ("not json", "[]", '{"t":"move"}', '{"t":"hello","name":"Eve","world":"K","x":NaN}', "[" * 8000):
            client = await self.open()
            await client.socket.send(raw)
            with self.assertRaises(ConnectionClosed):
                await asyncio.wait_for(client.socket.recv(), 5)
        self.assertEqual(self.server.game.players, {})

    async def test_flood_is_closed(self) -> None:
        anna, _ = await self.join("Anna")
        with self.assertRaises(ConnectionClosed):
            for number in range(1000):
                await anna.send("ping", n=number)
            while True:
                await asyncio.wait_for(anna.socket.recv(), 5)

    async def test_new_accounts_are_limited_per_address(self) -> None:
        with mock.patch.object(transport, "NEW_ACCOUNTS_PER_HOUR", 1):
            await self.join("Anna")
            client = await self.open()
            await client.send("hello", name="OneMore", world="Kazan", x=0, y=0, z=0, yaw=0)
            self.assertEqual((await client.until("error"))["code"], "too_many_accounts")

    async def test_health_page(self) -> None:
        def read() -> bytes:
            return urllib.request.urlopen(f"http://127.0.0.1:{self.port}/health", timeout=5).read()

        self.assertEqual(await asyncio.to_thread(read), b"ok\n")

    async def test_browser_visit_gets_a_page(self) -> None:
        def read(path: str) -> tuple[int, str]:
            with urllib.request.urlopen(f"http://127.0.0.1:{self.port}{path}", timeout=5) as answer:
                return answer.status, answer.read().decode()

        status, page = await asyncio.to_thread(read, "/")
        self.assertEqual(status, 200)
        self.assertIn(f"ws://127.0.0.1:{self.port}", page)
        with self.assertRaises(urllib.error.HTTPError) as missing:
            await asyncio.to_thread(read, "/favicon.ico")
        self.assertEqual(missing.exception.code, 404)
