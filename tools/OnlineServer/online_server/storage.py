# License terms: see repository root LICENSE.
"""Durable player state in SQLite. Every method commits before it returns."""

from __future__ import annotations

import hashlib
import secrets
import sqlite3

SCHEMA = """
CREATE TABLE IF NOT EXISTS accounts (
    id INTEGER PRIMARY KEY,
    name TEXT NOT NULL UNIQUE COLLATE NOCASE,
    token_hash TEXT NOT NULL UNIQUE,
    health REAL NOT NULL,
    daily_day INTEGER NOT NULL DEFAULT 0,
    daily_streak INTEGER NOT NULL DEFAULT 0,
    rewarded_day INTEGER NOT NULL DEFAULT 0,
    rewarded_count INTEGER NOT NULL DEFAULT 0
);
CREATE TABLE IF NOT EXISTS items (
    account INTEGER NOT NULL REFERENCES accounts(id),
    item TEXT NOT NULL,
    quantity INTEGER NOT NULL CHECK (quantity > 0),
    PRIMARY KEY (account, item)
);
CREATE TABLE IF NOT EXISTS positions (
    account INTEGER NOT NULL REFERENCES accounts(id),
    world TEXT NOT NULL,
    x REAL NOT NULL, y REAL NOT NULL, z REAL NOT NULL, yaw REAL NOT NULL,
    spawn_x REAL NOT NULL, spawn_y REAL NOT NULL, spawn_z REAL NOT NULL,
    PRIMARY KEY (account, world)
);
-- One row per direction. A friendship is two accepted rows.
CREATE TABLE IF NOT EXISTS friends (
    account INTEGER NOT NULL REFERENCES accounts(id),
    friend INTEGER NOT NULL REFERENCES accounts(id),
    accepted INTEGER NOT NULL,
    PRIMARY KEY (account, friend)
);
CREATE TABLE IF NOT EXISTS scores (
    board TEXT NOT NULL,
    account INTEGER NOT NULL REFERENCES accounts(id),
    value INTEGER NOT NULL,
    PRIMARY KEY (board, account)
);
"""


class NameTaken(Exception):
    pass


def _hash(token: str) -> str:
    return hashlib.sha256(token.encode("utf-8")).hexdigest()


class Storage:
    def __init__(self, path: str) -> None:
        self.db = sqlite3.connect(path)
        self.db.row_factory = sqlite3.Row
        self.db.execute("PRAGMA journal_mode=WAL")
        self.db.execute("PRAGMA foreign_keys=ON")
        self.db.executescript(SCHEMA)

    def close(self) -> None:
        self.db.close()

    # Accounts

    def register(self, name: str, health: float, starter: dict[str, int]) -> tuple[sqlite3.Row, str]:
        token = secrets.token_urlsafe(32)
        try:
            with self.db:
                account = self.db.execute(
                    "INSERT INTO accounts (name, token_hash, health) VALUES (?, ?, ?)",
                    (name, _hash(token), health),
                ).lastrowid
                self._write_items(account, starter)
        except sqlite3.IntegrityError as error:
            raise NameTaken(name) from error
        return self.account(account), token

    def authenticate(self, token: str) -> sqlite3.Row | None:
        return self.db.execute("SELECT * FROM accounts WHERE token_hash = ?", (_hash(token),)).fetchone()

    def account(self, account: int) -> sqlite3.Row:
        return self.db.execute("SELECT * FROM accounts WHERE id = ?", (account,)).fetchone()

    def find(self, name: str) -> sqlite3.Row | None:
        return self.db.execute("SELECT * FROM accounts WHERE name = ?", (name,)).fetchone()

    def save_sessions(self, sessions: list[tuple]) -> None:
        with self.db:
            for account, world, health, pos, yaw, spawn in sessions:
                self.db.execute("UPDATE accounts SET health = ? WHERE id = ?", (health, account))
                self.db.execute(
                    "INSERT OR REPLACE INTO positions VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)",
                    (account, world, *pos, yaw, *spawn),
                )

    def position(self, account: int, world: str) -> sqlite3.Row | None:
        return self.db.execute(
            "SELECT * FROM positions WHERE account = ? AND world = ?", (account, world)
        ).fetchone()

    # Items

    def items(self, account: int) -> dict[str, int]:
        rows = self.db.execute("SELECT item, quantity FROM items WHERE account = ?", (account,))
        return {row["item"]: row["quantity"] for row in rows}

    def save_items(self, account: int, items: dict[str, int]) -> None:
        with self.db:
            self._write_items(account, items)

    def _write_items(self, account: int, items: dict[str, int]) -> None:
        self.db.execute("DELETE FROM items WHERE account = ?", (account,))
        self.db.executemany("INSERT INTO items VALUES (?, ?, ?)", [(account, k, v) for k, v in items.items()])

    # Rewards. The claim marker and the items commit together, so a crash
    # can neither lose a claimed bonus nor pay it twice.

    def claim_daily(self, account: int, day: int, streak: int, items: dict[str, int]) -> None:
        with self.db:
            self.db.execute(
                "UPDATE accounts SET daily_day = ?, daily_streak = ? WHERE id = ?", (day, streak, account)
            )
            self._write_items(account, items)

    def claim_match(self, account: int, day: int, count: int, items: dict[str, int]) -> None:
        with self.db:
            self.db.execute(
                "UPDATE accounts SET rewarded_day = ?, rewarded_count = ? WHERE id = ?", (day, count, account)
            )
            self._write_items(account, items)

    # Friends

    def friend_rows(self, account: int) -> list[sqlite3.Row]:
        """Accepted friends plus requests this account received."""
        return self.db.execute(
            "SELECT a.id, a.name, f.accepted FROM friends f JOIN accounts a ON a.id = f.account "
            "WHERE f.friend = ? ORDER BY a.name",
            (account,),
        ).fetchall()

    def are_friends(self, a: int, b: int) -> bool:
        return self._friend_state(a, b) == 1

    def has_requested(self, sender: int, receiver: int) -> bool:
        return self._friend_state(sender, receiver) == 0

    def _friend_state(self, a: int, b: int) -> int | None:
        row = self.db.execute("SELECT accepted FROM friends WHERE account = ? AND friend = ?", (a, b)).fetchone()
        return None if row is None else row["accepted"]

    def friend_count(self, account: int) -> int:
        """Friends plus requests this account sent."""
        return self.db.execute("SELECT COUNT(*) FROM friends WHERE account = ?", (account,)).fetchone()[0]

    def request_friend(self, sender: int, receiver: int) -> None:
        with self.db:
            self.db.execute("INSERT OR IGNORE INTO friends VALUES (?, ?, 0)", (sender, receiver))

    def accept_friend(self, a: int, b: int) -> None:
        with self.db:
            self.db.executemany("INSERT OR REPLACE INTO friends VALUES (?, ?, 1)", [(a, b), (b, a)])

    def remove_friend(self, a: int, b: int) -> None:
        with self.db:
            self.db.executemany("DELETE FROM friends WHERE account = ? AND friend = ?", [(a, b), (b, a)])

    # Leaderboards

    def add_score(self, board: str, account: int, amount: int = 1) -> None:
        with self.db:
            self.db.execute(
                "INSERT INTO scores VALUES (?, ?, ?) "
                "ON CONFLICT (board, account) DO UPDATE SET value = value + excluded.value",
                (board, account, amount),
            )

    def best_time(self, board: str, account: int, milliseconds: int) -> None:
        with self.db:
            self.db.execute(
                "INSERT INTO scores VALUES (?, ?, ?) "
                "ON CONFLICT (board, account) DO UPDATE SET value = MIN(value, excluded.value)",
                (board, account, milliseconds),
            )

    def leaderboard(self, board: str, ascending: bool, limit: int = 20) -> list[dict]:
        order = "ASC" if ascending else "DESC"
        rows = self.db.execute(
            "SELECT a.name, s.value FROM scores s JOIN accounts a ON a.id = s.account "
            f"WHERE s.board = ? ORDER BY s.value {order}, a.name LIMIT ?",
            (board, limit),
        )
        return [{"rank": i, "name": row["name"], "value": row["value"]} for i, row in enumerate(rows, 1)]
