# ProjectOnlinePlay

Connects the running game to an
[online server](../../../tools/OnlineServer/README.md) over WebSocket. The
server owns health, items, scores and assigned positions. This plugin sends
the player's requests and shows the answers in the current world.

Online play runs on top of the normal game mode. No separate map or mode is
needed. The [online panel](../../UI/ProjectOnlineUI/README.md) owns the
controls.

## Parts

| Part | Role |
|---|---|
| [UOnlinePlaySubsystem](Source/ProjectOnlinePlay/Public/OnlinePlaySubsystem.h) | Connection, requests and the lists shown on the panel |
| [FOnlinePawnSync](Source/ProjectOnlinePlay/Private/OnlinePawnSync.h) | Keeps the local pawn's health and items equal to the server's |
| [AOnlineRemotePlayer](Source/ProjectOnlinePlay/Public/OnlineRemotePlayer.h) | Another player, drawn 100 ms in the past for smooth movement |
| [AOnlineMarker](Source/ProjectOnlinePlay/Public/OnlineMarker.h) | Dropped loot and race checkpoints |

[IOnlinePlayService](../../Foundation/ProjectCore/Source/ProjectCore/Public/Services/IOnlinePlayService.h)
tells [ProjectSinglePlay](../ProjectSinglePlay/README.md) not to reload the map
on death while the server handles respawn.

## Behavior to know

- Health and items are reached through ProjectCore interfaces. Damage, pickups
  and drops made by the game are found by comparing with the last known state
  ten times a second, then reported.
- Joining replaces the items that the server knows about with the player's
  online items. Other items, such as quest keys, are left alone.
- A session belongs to one world. Travel closes it and joins again in the new
  world. A lost connection is retried every three seconds.
- The account token is kept in the user's `GameUserSettings.ini`, one for each
  server address.
- Other players have no attack animation yet.

## Start without the panel

```text
-OnlineServer=ws://127.0.0.1:7788 -OnlineName=Anna
```
