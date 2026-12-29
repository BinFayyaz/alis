# Public Tools

This directory contains the world data toolchain, the build service, the online
server and documentation for integrating the standalone launcher.

- [World tools](World/README.md) - bootstrap, source ingestion, canonical
  compilation, validation, and Unreal realization routes.
- [Build Service](BuildService/README.md) - Rust workspace for build ordering,
  Unreal builds, artifact packaging and publication.
- [Online Server](OnlineServer/README.md) - WebSocket server for online play:
  players, combat, friends, minigames, leaderboards and rewards.
- [Launcher](Launcher/README.md) - game integration documentation. The launcher
  executable and its build workspace live outside this repository.

For project compilation and testing, use the [build router](../docs/build/README.md)
and [testing router](../docs/testing/README.md).
