# <a name="alis"></a>ALIS &mdash; World&nbsp;Reborn

ALIS is an open-source survival game prototype that recreates real places
in Unreal Engine.

<p align="center">
  <br>
  <strong>
    <a href="#quick-start">&#x25B6;&#xFE0E;&nbsp;Quick&nbsp;Start</a>&nbsp;&nbsp;|&nbsp;
    <a href="#servers">&#x25A3;&nbsp;Servers</a>&nbsp;&nbsp;|&nbsp;
    <a href="#world-reconstruction">&#x25CE;&nbsp;World&nbsp;Reconstruction</a>&nbsp;&nbsp;|&nbsp;
    <a href="#repository">&#x25C8;&nbsp;Repository</a>&nbsp;&nbsp;|&nbsp;
    <a href="#project">&#x25C6;&nbsp;Project</a>&nbsp;&nbsp;|&nbsp;
    <a href="#community">&#x1F499;&nbsp;Community</a>
  </strong>
  <br><br>
</p>

<p align="center">
  <kbd>
    <a href="https://www.youtube.com/watch?v=eIJHYsPgNnM" title="Watch the ALIS trailer on YouTube"><picture>
      <source srcset="https://fall.is/assets/media/alis-trailer-loop.avif" type="image/avif">
      <img src="https://img.youtube.com/vi/eIJHYsPgNnM/maxresdefault.jpg" alt="ALIS - World Reborn trailer - watch on YouTube" width="256">
    </picture></a>
    <br><br><b>World Reborn</b> - trailer<br><br>
  </kbd>
  <kbd>
    <a href="https://youtu.be/zZOI2uBskSA" title="Watch the ALIS world generation video on YouTube"><picture>
      <source srcset="https://fall.is/assets/media/alis-worldgen-loop.avif" type="image/avif">
      <img src="https://img.youtube.com/vi/zZOI2uBskSA/maxresdefault.jpg" alt="Build the Game - watch on YouTube" width="256">
    </picture></a>
    <br><br><b>Build the Game</b> - world generation<br><br>
  </kbd>
  <kbd>
    <a href="https://youtu.be/QWI4DgoSbkM" title="Watch the ALIS 3.0.0 trailer on YouTube"><picture>
      <source srcset="https://fall.is/assets/media/alis-daylight-loop.avif" type="image/avif">
      <img src="https://img.youtube.com/vi/QWI4DgoSbkM/maxresdefault.jpg" alt="The World Breathes - watch the ALIS 3.0.0 trailer on YouTube" width="256">
    </picture></a>
    <br><br><b>The World Breathes</b> - daylight<br><br>
  </kbd>
  <br><br>
</p>

## <a name="quick-start"></a>&#x25B6;&#xFE0E; Quick Start

| <h3>:video_game: Play ALIS</h3> | <h3>:hammer_and_wrench: Develop ALIS</h3> |
|:---:|:---:|
| Play on Windows without installing Unreal&nbsp;Engine. | Use the exact release tag and matching developer&nbsp;files. |
| [**Player guide**](docs/quickstart/player/README.md) | [**Developer guide**](docs/quickstart/developer/README.md) |

<br>

## <a name="servers"></a>&#x25A3; Servers

ALIS can be played alone, or online through a small WebSocket server that owns
health, loot, scores and rewards. Run the server on your own machine to test,
or host it on the internet to play with others. It needs Python 3.12 or newer,
or Docker; it does not need Unreal Engine.

| Route | Use it for |
|---|---|
| [Local server](#local-server) | Testing online play on one machine |
| [Hosted server](#hosted-server) | Playing with others over the internet |

### <a name="local-server"></a>Local server

From the repository root, with Python:

```sh
cd tools/OnlineServer
python -m pip install -r requirements.txt
python -m online_server
```

Or with Docker:

```sh
docker build -t online-server tools/OnlineServer
docker run -p 7788:7788 -v online-data:/data online-server
```

The server answers on `ws://127.0.0.1:7788` and keeps accounts in
`online.sqlite3` in the folder you started it from, or in the `online-data`
volume with Docker. Opening that address in a browser shows a short page, not
a game; only the game connects. For a second player on your network, start it
with `--host 0.0.0.0` and use this machine's address instead of `127.0.0.1`.

In the game, press `O`, enter `ws://127.0.0.1:7788` and a name, then choose
Connect. The first visit creates the account. To skip the panel, start the game
with:

```text
-OnlineServer=ws://127.0.0.1:7788 -OnlineName=Anna
```

### <a name="hosted-server"></a>Hosted server

Run the same server on a host that players can reach, with TLS so `wss://`
protects each player's account token:

```sh
cd tools/OnlineServer
python -m online_server --host 0.0.0.0 --database /var/lib/alis/online.sqlite3 \
  --tls-cert /etc/ssl/alis/fullchain.pem --tls-key /etc/ssl/alis/privkey.pem
```

Players then connect to `wss://<your host>:7788`. A proxy that already serves
`wss://` can forward to the server on `127.0.0.1:7788` instead.

Before inviting players:

- **Back up the database.** It holds every account, item and score.
- **Plan sign-ups.** New accounts are limited to 20 per hour for one network
  address; behind a proxy every player shares its address, so limit sign-ups
  there instead.
- **Tune the rules.** [rules.json](tools/OnlineServer/online_server/rules.json)
  holds speeds, damage, rewards, drop chances and race courses; pass a changed
  copy with `--rules`.
- **Know the limits.** The server has no copy of the world, so it cannot see
  walls, and one process serves everyone.

The [Online Server](tools/OnlineServer/README.md) guide holds the full
reference, including the protocol, rules and tests. The
[online play plugin](Plugins/Gameplay/ProjectOnlinePlay/README.md) covers the
in-game side.

<br>

## <a name="world-reconstruction"></a>&#x25CE; World Reconstruction

ALIS recreates real places at roughly **1:1 horizontal scale**,
bringing real-world geography into a playable world.

| Component | How it works |
|---|---|
| **Geography** | [OpenStreetMap](Plugins/World/ProjectWorldData/README.md#geographic-data-sources) provides roads, buildings and waterways.<br>Map data &copy; [OpenStreetMap contributors](https://www.openstreetmap.org/copyright) ([ODbL 1.0](https://opendatacommons.org/licenses/odbl/1-0/)). |
| **Elevation** | [Copernicus DEM GLO-30](tools/World/SourceIngestion/elevation_sources.md#copernicus-glo-30) provides surface elevations. |
| **Generation** | The [world compiler](tools/World/CanonicalCompilation/README.md#flow) transforms geographic data into world cells. [World generation guide](docs/quickstart/developer/world-generation.md) |
| **Traceability** | [Source records](Plugins/World/ProjectWorldData/README.md#trace-a-mapped-feature) distinguish mapped dimensions from inferred ones. |

<br>

## <a name="repository"></a>&#x25C8; Repository

| Directory | Responsibility |
|---|---|
| [Plugins](Plugins/README.md) | World generation, gameplay systems, character behavior, UI and editor tools |
| [Tools](tools/README.md) | Map data processing, world compilation, Rust build service and launcher integration docs |
| [Source](Source/README.md) | Game startup, plugin integration and Unreal build targets |
| [Config](Config/) | Unreal Engine settings, input mappings, gameplay tags and device profiles |
| [Scripts](scripts/README.md) | Build automation, validation, automated tests and release packaging |
| [Docs](docs/README.md) | Architecture, developer guides, testing strategy and release procedures |

<br>

## <a name="project-and-community"></a><a name="project"></a>&#x25C6; Project

| Resource | What it covers |
|---|---|
| [Vision](VISION.md) | How ALIS connects survival gameplay, real places and practical skills |
| [Licensing](LICENSE) | Which licenses apply to each component and how to check third-party terms |
| [Branding](TRADEMARKS.md) | When you can use the ALIS name and logo in forks, videos and other projects |
| [Security](SECURITY.md) | Which versions receive fixes and how to report a vulnerability privately |

<br>

## <a name="community"></a>&#x1F499; Community

| Resource | How to participate |
|---|---|
| [Discussions](https://github.com/fallintodusk/alis/discussions) | Ask for help, share ideas or discuss a proposed change |
| [Issues](https://github.com/fallintodusk/alis/issues/new/choose) | Report a reproducible gameplay, build or tooling problem |
| [Contributing](CONTRIBUTING.md) | Prepare, test and submit a pull request |
| [Community pact](ALIS_PACT.md) | Read the project's commitments to players, contributors and server hosts |
