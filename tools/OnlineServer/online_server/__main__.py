# License terms: see repository root LICENSE.
"""Command line entry point: python -m online_server"""

from __future__ import annotations

import argparse
import asyncio
import json
import logging
import signal
import ssl
from pathlib import Path

from .game import Game
from .server import OnlineServer
from .storage import Storage


async def serve_until_stopped(server: OnlineServer, args: argparse.Namespace, tls: ssl.SSLContext | None) -> None:
    task = asyncio.create_task(server.run(args.host, args.port, tls))
    for name in (signal.SIGINT, signal.SIGTERM):
        try:
            asyncio.get_running_loop().add_signal_handler(name, task.cancel)
        except NotImplementedError:  # Windows event loops
            pass
    try:
        await task
    except asyncio.CancelledError:
        logging.getLogger("online_server").info("stopping")


def main() -> None:
    parser = argparse.ArgumentParser(prog="online_server", description="ALIS online play server")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=7788)
    parser.add_argument("--database", default="online.sqlite3")
    parser.add_argument("--rules", type=Path, help="JSON file that replaces the built-in rules")
    parser.add_argument("--tls-cert", help="certificate chain; enables wss://")
    parser.add_argument("--tls-key")
    args = parser.parse_args()
    logging.basicConfig(level=logging.INFO, format="%(asctime)s %(levelname)s %(message)s")
    # Its connection lines would repeat every health check.
    logging.getLogger("websockets").setLevel(logging.WARNING)

    tls = None
    if args.tls_cert:
        tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        tls.load_cert_chain(args.tls_cert, args.tls_key)
    rules = json.loads(args.rules.read_text(encoding="utf-8")) if args.rules else None
    storage = Storage(args.database)
    try:
        asyncio.run(serve_until_stopped(OnlineServer(Game(storage, rules)), args, tls))
    finally:
        storage.close()


if __name__ == "__main__":
    main()
