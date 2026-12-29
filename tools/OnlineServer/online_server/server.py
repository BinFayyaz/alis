# License terms: see repository root LICENSE.
"""WebSocket transport: connections, limits and the fixed-rate game loop."""

from __future__ import annotations

import asyncio
import http
import json
import logging
import ssl
import time

from websockets.asyncio.server import ServerConnection, serve
from websockets.exceptions import ConnectionClosed

from .common import Refused
from .game import Game, Player

LOG = logging.getLogger("online_server")
HELLO_SECONDS = 10
MAX_MESSAGE_BYTES = 8192
MESSAGES_PER_SECOND = 60
MESSAGE_BURST = 120
MAX_QUEUE = 1000
NEW_ACCOUNTS_PER_HOUR = 20  # for one network address

BROWSER_PAGE = """\
ALIS online server

This address speaks WebSocket, not web pages. In the game, press O, enter this
address in the online panel and choose Connect:

  {scheme}://{host}

Health check: /health
"""


def _reject_constant(value: str) -> None:
    raise ValueError(value)


def decode(raw: str | bytes) -> dict:
    """Parse one message. NaN and Infinity are not valid JSON and are refused."""
    message = json.loads(raw, parse_constant=_reject_constant)
    if not isinstance(message, dict):
        raise ValueError("message is not an object")
    return message


class Outbox:
    """Messages waiting for one connection. A client that stops reading is dropped."""

    def __init__(self, connection: ServerConnection) -> None:
        self.connection = connection
        self.queue: asyncio.Queue[str] = asyncio.Queue(MAX_QUEUE)
        self.overflowed = False

    def put(self, message: dict) -> None:
        if self.overflowed:
            return
        try:
            self.queue.put_nowait(json.dumps(message, separators=(",", ":")))
        except asyncio.QueueFull:
            self.overflowed = True
            self.connection.transport.abort()

    async def run(self) -> None:
        try:
            while True:
                await self.connection.send(await self.queue.get())
        except ConnectionClosed:
            pass


class OnlineServer:
    def __init__(self, game: Game) -> None:
        self.game = game
        self.connections: dict[int, ServerConnection] = {}
        self.new_accounts: dict[str, list[float]] = {}
        self.secure = False

    async def run(
        self, host: str, port: int, tls: ssl.SSLContext | None = None,
        ready: asyncio.Future | None = None,
    ) -> None:
        self.secure = tls is not None
        # Compression adds delay and gains little on messages this small.
        async with serve(
            self.handle, host, port, ssl=tls, compression=None,
            max_size=MAX_MESSAGE_BYTES, process_request=self.http_request,
        ) as server:
            address = server.sockets[0].getsockname()
            LOG.info("listening on %s:%s", address[0], address[1])
            if ready:
                ready.set_result(address[1])
            await self.loop()

    def http_request(self, connection: ServerConnection, request):
        """Answer plain HTTP, such as a browser visit, instead of failing the handshake."""
        if request.path == "/health":
            return connection.respond(http.HTTPStatus.OK, "ok\n")
        if request.headers.get("Upgrade", "").lower() == "websocket":
            return None
        LOG.info(
            "HTTP request for %s from %s", request.path,
            request.headers.get("User-Agent", "an unnamed client"),
        )
        if request.path != "/":
            return connection.respond(http.HTTPStatus.NOT_FOUND, "Not found\n")
        page = BROWSER_PAGE.format(
            scheme="wss" if self.secure else "ws", host=request.headers.get("Host", ""),
        )
        return connection.respond(http.HTTPStatus.OK, page)

    async def loop(self) -> None:
        interval = 1 / self.game.rules["tick_rate"]
        due = time.monotonic()
        while True:
            try:
                self.game.tick(time.monotonic())
            except Exception:
                LOG.exception("tick failed")
            due += interval
            behind = time.monotonic() - due
            if behind > 1:
                LOG.warning("game loop is %.1f s behind", behind)
                due = time.monotonic()
            await asyncio.sleep(max(0, due - time.monotonic()))

    async def handle(self, connection: ServerConnection) -> None:
        outbox = Outbox(connection)
        player = None
        try:
            player = await self.greet(connection, outbox)
            if player is None:
                return
            sender = asyncio.create_task(outbox.run())
            try:
                await self.receive(connection, player)
            finally:
                sender.cancel()
        except ConnectionClosed:
            pass
        finally:
            if player is not None:
                self.game.leave(player, time.monotonic())
                if self.connections.get(player.id) is connection:
                    del self.connections[player.id]
                LOG.info("%s left", player.name)

    async def greet(self, connection: ServerConnection, outbox: Outbox) -> Player | None:
        try:
            hello = decode(await asyncio.wait_for(connection.recv(), HELLO_SECONDS))
            if hello.get("t") != "hello":
                raise ValueError("first message is not hello")
            if not hello.get("token"):
                self.limit_new_accounts(connection)
            player, replaced = self.game.join(hello, outbox.put, time.monotonic())
        except Refused as error:
            await connection.send(json.dumps(
                {"t": "error", "code": error.code, "text": str(error), "for": "hello"}))
            await connection.close(1008, error.code)
            return None
        except (ValueError, RecursionError, TimeoutError):
            await connection.close(1008, "bad hello")
            return None
        previous = self.connections.get(player.id)
        self.connections[player.id] = connection
        if replaced is not None and previous is not None:
            asyncio.create_task(previous.close(4001, "signed in elsewhere"))
        LOG.info("%s joined %s", player.name, player.world)
        return player

    def limit_new_accounts(self, connection: ServerConnection) -> None:
        now = time.monotonic()
        address = str(connection.remote_address[0])
        recent = [at for at in self.new_accounts.get(address, []) if now - at < 3600]
        if len(recent) >= NEW_ACCOUNTS_PER_HOUR:
            raise Refused("too_many_accounts", "Too many new players from your network. Try again later.")
        self.new_accounts[address] = [*recent, now]

    async def receive(self, connection: ServerConnection, player: Player) -> None:
        allowance, last = float(MESSAGE_BURST), time.monotonic()
        async for raw in connection:
            now = time.monotonic()
            allowance = min(MESSAGE_BURST, allowance + (now - last) * MESSAGES_PER_SECOND) - 1
            last = now
            if allowance < 0:
                # A closing handshake would wait behind everything still unread.
                LOG.warning("%s sent too many messages", player.name)
                connection.transport.abort()
                return
            # A newer sign-in owns this account now.
            if self.game.players.get(player.id) is not player:
                return
            try:
                message = decode(raw)
            except (ValueError, RecursionError):
                await connection.close(1007, "bad message")
                return
            self.game.handle(player, message, now)
