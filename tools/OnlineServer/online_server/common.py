# License terms: see repository root LICENSE.
"""Refusals, message fields and distances shared by every rule."""

from __future__ import annotations

import math

WORLD_LIMIT = 1e9
Vec = tuple[float, float, float]


class Refused(Exception):
    """A request the rules do not allow. `code` is stable; the text is for players."""

    def __init__(self, code: str, text: str) -> None:
        super().__init__(text)
        self.code = code


def number(message: dict, key: str, limit: float = WORLD_LIMIT) -> float:
    value = message.get(key)
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        raise Refused("bad_message", f"'{key}' must be a number.")
    if abs(value) > limit or not math.isfinite(value):
        raise Refused("bad_message", f"'{key}' is out of range.")
    return float(value)


def text(message: dict, key: str) -> str:
    value = message.get(key)
    if not isinstance(value, str) or len(value) > 200 or not value.isprintable():
        raise Refused("bad_message", f"'{key}' must be text.")
    return value


def flat_distance(a: Vec, b: Vec) -> float:
    return math.hypot(a[0] - b[0], a[1] - b[1])
