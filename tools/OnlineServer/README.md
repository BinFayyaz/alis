# Online Server

WebSocket server for ALIS online play. It decides health, kills, loot, scores
and rewards, checks movement, and keeps player accounts in SQLite. The game
connects to it through
[ProjectOnlinePlay](../../Plugins/Gameplay/ProjectOnlinePlay/README.md).

## Run

With Docker, from this directory:

```sh
docker build -t online-server .
docker run -p 7788:7788 -v online-data:/data online-server
```

With Python 3.12 or newer:

```sh
python -m pip install -r requirements.txt
python -m online_server --host 0.0.0.0
```

In the game, press `O`, enter `ws://<server address>:7788` and a name, and
choose Connect. The first visit creates the account. The game keeps a secret
token for later visits, so there is no password and no recovery if it is lost.

`GET /health` answers `ok` while the server runs. Opening the server address in
a browser shows a short page with the address to enter in the game; the game
itself connects with `ws://`.

## Host on the internet

- Use TLS. Without it, anyone on the path can read a player's token and take
  the account. Pass `--tls-cert` and `--tls-key`, or put the server behind a
  proxy that handles `wss://`.
- New accounts are limited to 20 per hour for one network address. Behind a
  proxy all players share its address, so limit sign-ups there instead.
- Back up the database file. It holds every account, item and score.

## Rules

[rules.json](online_server/rules.json) holds all numbers: speeds, damage,
rewards, drop chances, race courses. Pass a changed copy with `--rules`. Item
names are object definition ids from
[ProjectObject](../../Plugins/Resources/ProjectObject/README.md).

| Topic | Rule |
|---|---|
| Movement | Positions are accepted only at possible speeds. A refused move returns the player to the last accepted place. |
| Death | All items drop as loot for five minutes. The victim returns at full health where they first entered that world. |
| Leaving a fight | Disconnecting within ten seconds of player damage counts as a death. |
| Friends | Friends cannot hurt each other outside minigames. |
| Teleport | Needs an accepted request from an online friend in the same world. Neither side may be fighting. |
| Minigames | They start where the host stands. Deaths cost no items, and everyone returns to where they were. |
| Leaderboards | Repeat kills of one player count once in ten minutes. A solo race is a time trial: it ranks but does not pay. |
| Rewards | Ten paid matches each UTC day. One daily bonus each UTC day, with a rare item on every seventh day in a row. |

## Limits

- The server has no copy of the world. It cannot see walls, so it accepts
  movement and hits through them.
- Item pickups happen in each player's own game. The server accepts them up to
  a rate limit, which slows cheating but does not prevent it.
- `allow_preview_flight` is on because the current worlds start in flight mode.
  It raises the speed limit to 630 m/s outside minigames. Turn it off for a
  server where everyone walks.
- Dropped loot is lost when the server restarts.
- One process serves everyone. There is no sharing of load between servers.

## Code

| File | Owns |
|---|---|
| [server.py](online_server/server.py) | Connections, message limits and the 20 Hz loop |
| [game.py](online_server/game.py) | Players, sign-in, movement checks and state updates |
| [combat.py](online_server/combat.py) | Health, attacks, death, loot and item changes |
| [social.py](online_server/social.py) | Friends and teleport requests |
| [minigames.py](online_server/minigames.py) | Races and deathmatch |
| [rewards.py](online_server/rewards.py) | Daily bonus, match rewards and leaderboards |
| [storage.py](online_server/storage.py) | SQLite |

Messages are described in [PROTOCOL.md](PROTOCOL.md).

## Test

```sh
python -m unittest
```

`tests/test_server.py` connects real WebSocket clients to a real server. The
other tests drive the rules with a clock of their own.
