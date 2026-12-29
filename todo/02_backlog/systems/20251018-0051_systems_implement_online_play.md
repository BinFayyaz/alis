# Implement Online Play

Status: first route implemented, not yet verified in the engine

## Current state

[ProjectOnlinePlay](../../../Plugins/Gameplay/ProjectOnlinePlay/README.md)
connects the game to a self-hosted
[online server](../../../tools/OnlineServer/README.md). The server has automated
tests.

## Open work

- [ ] Compile the plugins in Unreal and play a session with two game clients.
- [ ] Check that other players' bodies animate from server movement.
- [ ] Add an attack animation for the local player and for others.
- [ ] Share world pickups, so the server no longer has to trust them.

## Investigation boundary

- Define the smallest supported online-play product route and backend first.
- Keep session/party capability contracts separate from game-mode composition.
- Reuse ProjectLoading for travel execution and ProjectUI owners for
  presentation without moving their state authority.
- Establish server authority, disconnect/rejoin, cancellation, and error
  translation before adding menu flows.
- Prove a local backend route before selecting an external service.

Do not document planned types or flows as implemented behavior.
