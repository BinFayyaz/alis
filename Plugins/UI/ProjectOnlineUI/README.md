# ProjectOnlineUI

Panel and keys for [online play](../../Gameplay/ProjectOnlinePlay/README.md).

| Key | Action |
|---|---|
| `O` | Open the online panel |
| Left mouse button | Attack |
| `G` | Take the nearest loot |
| `Y`, `N` | Accept or refuse the newest teleport request |

The panel has sign-in fields and four tabs: friends, games, leaderboards and
rewards. Short messages use the existing thought toast through `IMindService`.

## Flow

`UOnlinePlaySubsystem` -> `UOnlinePanelViewModel` (rows and actions) ->
`UW_OnlinePanel` ([layout](Data/OnlinePanel.json))

`UProjectOnlineUIBootstrap` binds the session to the view model and adds the
keys on an input component of its own, so controllers do not depend on online
play.
