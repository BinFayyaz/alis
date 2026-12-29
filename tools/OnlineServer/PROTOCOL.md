# Online Protocol

JSON text messages over one WebSocket. Every message is an object whose `t`
names its type. Positions are Unreal centimetres, angles are degrees, and
speeds are centimetres per second. NaN and Infinity are refused.

Receivers skip unknown message types and unknown fields.

## Join

The first message must arrive within ten seconds:

```json
{"t":"hello","token":"...","name":"Anna","world":"/Game/Map","x":0,"y":0,"z":0,"yaw":0}
```

Without `token` the server creates an account called `name` and returns the
token once, in `welcome`. With `token`, `name` is ignored. A returning player
is moved to their saved position in that world.

If the server refuses, it sends `error` with `"for":"hello"` and closes.
Close code 4001 means the account signed in from somewhere else.

## Client to server

| `t` | Fields | Meaning |
|---|---|---|
| `move` | `e x y z yaw vx vy vz` | Position. `e` is the newest value received in `place`, or 0 |
| `attack` | `yaw`, `weapon?` | Hit the nearest player in that direction |
| `hurt` | `amount` | Damage from the game world |
| `use_item` | `n item` | Use one item |
| `items_changed` | `n gained lost` | Pickups and drops, as `{"ItemId": quantity}` |
| `loot` | `bag` | Take dropped loot |
| `friends` | | Ask for the friends list |
| `friend_add`, `friend_remove` | `name` | |
| `friend_reply` | `name accept` | |
| `tp_request` | `name` | Ask to teleport to a friend |
| `tp_reply` | `name accept` | Answer the friend `name`, who asked to come |
| `matches` | | Ask for open matches |
| `match_create` | `kind course?` | `race` or `deathmatch` |
| `match_join` | `id` | |
| `match_start`, `match_leave` | | |
| `leaderboard` | `board` | |
| `daily_claim` | | |
| `ping` | `n` | Answered with `pong` and the same `n` |

`n` is a report number that the client counts up. `items.ack` returns the
newest one a list includes, so a client can skip lists older than its reports.

Limits: 8192 bytes for one message, and 60 messages per second with a burst of
120. A client over the message limit is disconnected.

## Server to client

| `t` | Fields | Meaning |
|---|---|---|
| `welcome` | `id name token? tick_rate health max_health catalog ground_speed courses boards` | Joined |
| `error` | `code text for` | A request was refused. `code` is stable, `text` is for the player |
| `notice` | `text` | Information for the player |
| `player` | `id name` | Another player came near |
| `gone` | `id` | They left or moved away |
| `state` | `ms p` | Rows of `[id, x, y, z, yaw, vx, vy, vz, health, dead]` for players who changed. `ms` is the server clock |
| `place` | `e x y z yaw reason ground` | Move there now and send `e` from then on. `ground` asks the client to find the floor |
| `health` | `health` | |
| `attack` | `id target? damage?` | Someone attacked |
| `death` | `id victim killer respawn_in` | `killer` is empty when nobody did it |
| `items` | `items ack` | The complete item list |
| `bag` | `id x y z owner items` | Loot was dropped, or some of it was taken |
| `bag_gone` | `id` | |
| `looted` | `owner items` | What you took |
| `friends` | `friends incoming` | Friends with `online` and `same_world`, and names waiting for an answer |
| `tp_request` | `from seconds` | A friend asks to come |
| `tp_closed` | `name result` | `accepted`, `declined`, `expired`, `left` or `not_friends` |
| `matches` | `matches` | Matches open to join in this world |
| `match` | `id kind course phase host seconds players ...` | Your match. A race adds `checkpoints radius`, a deathmatch adds `center radius kill_limit` |
| `match_left` | `id` | You are out of the match |
| `checkpoint` | `id name passed total ms` | Race progress |
| `score` | `rows` | Deathmatch score |
| `match_over` | `id kind course results` | Final places. Place 0 did not finish |
| `reward` | `source items rare streak` | `rare` names the rare drop, or is empty |
| `daily` | `available streak` | |
| `leaderboard` | `id title time rows` | Values are milliseconds when `time` is true |

Match phases are `lobby`, `countdown` and `running`. Moves are ignored during
the countdown.
