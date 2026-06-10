# Minecraft-ish — a Minecraft clone in pure C++ and OpenGL

A single-binary Minecraft clone written from scratch in C++17 and OpenGL 3.3
core. The **only** dependency is GLFW (window/input); there is no GLEW/glad,
no GLM, no image or noise libraries, no networking library — the GL loader,
math, Perlin noise, PNG writer, bitmap font, **every block texture** and the
**multiplayer protocol (raw TCP sockets)** are all written in code here. No
asset files whatsoever.

## Building (this is the **macOS** branch)

```sh
brew install glfw
make -j                          # or: cmake -B build && cmake --build build
./mc
```

Targets macOS 10.9+ (Intel or Apple Silicon). macOS deprecated OpenGL in
10.14 but still ships GL 4.1 core, which covers the 3.3 core profile this
project uses; the required `GLFW_OPENGL_FORWARD_COMPAT` hint is set. The
socket layer uses `SO_NOSIGPIPE` here instead of Linux's `MSG_NOSIGNAL` --
that and the Homebrew-aware Makefile are the only differences from the
`linux` branch, and the network protocol is identical, so macOS and Linux
players can join the same world.

Note: this branch is maintained by patch from the Linux tree; it compiles
cleanly there, but has not been smoke-tested on actual macOS hardware.

## Features

**World**
- Infinite chunked terrain (16×128×16), streamed around the player with a
  multithreaded generator pool (generate → light → mesh pipeline, time-boxed
  per frame so it never hitches)
- Biomes from temperature/moisture noise: plains, forest, desert, tundra,
  mountains, ocean, beach — each with its own surface blocks, grass/foliage
  tint, trees (oak, birch, spruce), cacti, dead bushes, flowers, tall grass
- fbm heightmap with ridged-noise mountains, snow-capped peaks
- 3D-noise caves (spaghetti tunnels + cheese caverns), lava pools at depth,
  bedrock floor
- Ore veins by depth: coal, iron, gold, redstone, diamond
- Trees are pure functions of (x,z), so canopies straddle chunk borders with
  no cross-chunk patching

**Lighting (the real thing)**
- Two-channel 0–15 voxel light, exactly like Minecraft: sky light propagated
  downward at full strength and flood-filled sideways; block light emitted by
  torches (14), lava and glowstone (15)
- Incremental BFS add *and* removal on every block edit — dig a tunnel and
  the dark follows you, place a torch and warm light floods out
- Smooth lighting + per-vertex ambient occlusion (with the quad-flip trick to
  avoid diagonal artifacts), per-face directional shading
- Day/night cycle (20 min by default, like MC): moving sun and moon, stars,
  sunrise/sunset glow, fog and sky colors all follow the time of day;
  torch-lit areas stay warm at night

**Rendering**
- OpenGL 3.3 core, packed 20-byte chunk vertices, frustum-culled chunk AABBs
- Procedural 256×256 texture atlas — stone/dirt/grass noise, voronoi
  cobblestone, ring log tops, ore speckles, bookshelf spines, 10 crack
  stages... plus 32 animated frames each for water & lava (uploaded to the
  atlas on the fly)
- Translucent water pass (back-to-front), alpha-tested leaves/plants,
  blocky procedural clouds at y=140, distance fog, underwater/lava fog +
  screen tint
- Held block in the corner with swing animation and view bobbing; block
  selection outline; breaking crack overlay; block-break particles that
  collide with terrain and inherit local light

**Gameplay**
- Minecraft-style physics: AABB collision, walking 4.317 m/s, sprinting
  (Ctrl, +FOV kick), sneaking with **edge protection**, jumping ~1.25 blocks,
  swimming with buoyancy and climb-out, creative flying (double-tap Space)
- DDA raycast block picking (reach 5), timed breaking with per-block hardness
  in survival mode, instant in creative; placing with support rules (torches
  need solid ground, flowers need soil, cacti need sand...)
- Falling sand/gravel, torches/plants pop when support is removed, grass
  spreads to dirt and dies under opaque blocks (random ticks), water and lava
  placeable as static sources
- Hotbar (scroll / 1–9), block picker on **E** with every placeable block,
  middle-click pick-block, F3 debug screen (coords, biome, light levels,
  chunk stats, time, target block)

**Multiplayer (from-scratch TCP)**
- Play together over LAN or the internet: one player hosts
  (`./mc --host`), the other joins (`./mc --connect their.address`).
  There is also a dedicated headless server (`./mc --serve`) that runs
  without a window or GPU — ideal for a VPS
- Hand-rolled POSIX socket layer (non-blocking, buffered, dual-stack
  IPv4/IPv6) with length-prefixed little-endian packets — no libraries
- The world itself is never transferred: the server hands the seed to
  joining clients, who generate identical terrain locally; only **block
  edits** travel. The server keeps the full edit history, so late joiners
  receive everything ever built, and edits inside chunks a client hasn't
  generated yet are queued and applied when the chunk loads
- The server is authoritative: falling sand, popping torches and grass
  spread run server-side only and are broadcast as edits, so the two worlds
  can't diverge; your own edits are applied instantly (client prediction)
- Other players appear as classic blocky characters with procedurally
  painted skins (shirt color varies per player), walking and arm-swing
  animation, smooth 20 Hz interpolation, and name tags; positions, look
  direction and time of day stay in sync
- If the connection drops, the game keeps your world and continues in
  single-player

```sh
# player 1 (hosts and plays; port-forward 25565/tcp to reach across the internet)
./mc --host --name alice

# player 2
./mc --connect 203.0.113.7 --name bob       # or host:port / [ipv6]:port

# or: a dedicated headless server on a VPS, both players join it
./mc --serve --seed 42
```

## Controls

| Input | Action |
|---|---|
| WASD / mouse | move / look |
| Space | jump (double-tap: toggle fly in creative) |
| Shift / Ctrl | sneak (edge-safe) / sprint |
| Left / Right click | break / place |
| Middle click | pick block |
| Scroll, 1–9 | select hotbar slot |
| E | block picker |
| G | creative ⇄ survival |
| C (hold) | zoom |
| T (hold) | fast-forward time |
| F1 / F3 | hide HUD / debug overlay |
| V | toggle view bobbing |
| − / = | view distance down / up |
| P | save screenshot |
| F11 | fullscreen |
| Esc | pause / release mouse |

## CLI

```
./mc --seed 42 --view 12 --time 0.5 --survival
     --daylen 1200 --fullscreen --w 1920 --h 1080
     --pos X Y Z --look YAW PITCH --fly
     --frames N --shot out.png        # headless render for testing
```

## Code map

| File | Contents |
|---|---|
| `src/glcore.*` | minimal GL 3.3 loader (no glad/GLEW) |
| `src/vmath.h` | vectors, matrices, frustum |
| `src/noise.*` | seeded Perlin + fbm, coordinate hashing |
| `src/blocks.*` | block registry: textures, physics, light, support rules |
| `src/textures.*` | the whole texture atlas, painted pixel by pixel |
| `src/worldgen.*` | biomes, heightmap, caves, ores, trees, decorations |
| `src/world.*` | chunk storage, block edits, scheduled/random ticks |
| `src/light.*` | sky+block light BFS propagation and removal |
| `src/mesher.*` | face culling, AO, smooth light, liquids/plants/torch geometry |
| `src/player.*` | movement physics and collision |
| `src/raycast.h` | Amanatides–Woo voxel traversal |
| `src/particles.*` | block-break particles |
| `src/net.*` | TCP sockets, packet framing, byte serialization |
| `src/server.*` | authoritative server (embedded or dedicated headless) |
| `src/netclient.*` | join handshake, edit/state sync, remote player tracking |
| `src/playermodel.*` | blocky player models, procedural skins, name tags |
| `src/renderer.*` | shaders, all render passes, UI batching |
| `src/font.*` | built-in 5×7 bitmap font |
| `src/ui.*` | hotbar, picker, F3 overlay |
| `src/image.*` | dependency-free PNG writer |
| `src/main.cpp` | window, input, chunk streaming, game loop |

## Honest deviations from Minecraft

- World height is 128 (not 256/384); chunks are not persisted to disk (a
  hosted world lives as long as its server process)
- Water is static (source blocks only) — no flow cellular automaton
- No mobs, items, crafting, redstone, or sound (OpenGL only, as requested)
- Grass block sides use a pre-tinted texture instead of a tint overlay pass
- Multiplayer trusts clients (no anti-cheat/reach validation) and has no
  encryption — suitable for playing with a friend, like early MC
- POSIX sockets only for the network layer (Linux/macOS/BSD; no native Windows)
