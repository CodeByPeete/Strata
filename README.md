# Strata

**[Download Strata for Windows x64](https://github.com/CodeByPeete/Strata/releases/latest/download/Strata-Windows-x64.zip)** · [Interactive presentation](https://codebypeete.github.io/Strata/) · [PDF](https://codebypeete.github.io/Strata/Strata.pdf) · [Offline slides](Docs/Presentation/)

On Windows, choose **Extract All**, then double-click **StrataEditor.exe** in the extracted folder. Press **Ctrl+O** and click **Play** on any game. You need a Vulkan 1.3 graphics driver, but no SDK, compiler or installer.

Strata is a C++20 3D game engine with a desktop editor, a separate player and command-line authoring. Version 0.2 adds four complete, editable games alongside Skywatch Observatory. Press **Esc** to stop and **F11** to expand the view.

![Strata game library showing four projects](Docs/Games.png)

| Game | First move | What to explore |
| --- | --- | --- |
| [Duskwing](Games/Duskwing/Credits.md) | Space launches. Bank and climb with WASD. | Fly through 24 canyon gates. Try Cruise with C. Inspect the flight controller, moving scenery and guidance HUD. |
| [Bloomfold](Games/Bloomfold/Credits.md) | Space starts. Hop with the arrows. | Finish nine gardens by visiting each tile once. Z rewinds and H reveals a hint. Change the starting board on Orchard. |
| [Switchback](Games/Switchback/Credits.md) | Enter starts. Move with A/D and jump with Space. | Collect nine gears and activate three relays. Look at buffered jumps, ground rays, triggers and checkpoints. |
| [Driftglass](Games/Driftglass/Credits.md) | Space serves. Move with WASD. | Play air hockey against the computer. Press Tab for a second player on the arrows, or use [LAN play](Docs/Networking.md). |
| [Skywatch Observatory](Sandbox/Credits.md) | Press Play. Roll with WASD and jump with Space. | Move the lighthouse and watch its beacon follow. Scrub the flag animation, inspect the glass lantern or tune the lights. |

Launch any project directly with the player. Replace Duskwing with another game directory to switch.

```sh
./build/bin/StrataPlayer --project Games/Duskwing
```

[Editor guide](Docs/Editor.md) · [Lua and HUD](Docs/Scripting.md) · [Rendering and benchmarks](Docs/Rendering.md) · [JSON-RPC and MCP tools](Docs/Control.md) · [Testing and export](Docs/Automation.md)

## Strata 0.2: the Basalt follow-up

After the [original benchmark](#the-original-benchmark), I gave GPT-6.3 Astra one more engine task:

> Keep improving Strata until it matches the quality and detail of the Basalt engine. Build different demo games with it, too.

The model used [The Cherno's Basalt walkthrough](https://youtu.be/LazYwaT2yKw) to decide what to improve. It added animation, a game library, rendering optimizations and LAN play, then built four games to exercise those changes. These additions came **after** the timed 0.1 run.

The model's assessment was that full parity with Basalt remained unverified. It reported gaps in dedicated server support and advanced networking. Slides 28–32 compare the two engines using local Strata measurements and The Cherno's account of Basalt, without a shared hardware or scene benchmark.

## Inside Strata 0.2

The 36-slide talk follows a jump from Lua input to physics, audio and rendering. It uses all four games to explain engine decisions, examines a 5,000-cube rendering benchmark and compares Strata with The Cherno's Basalt walkthrough. Download the [self-contained HTML](Docs/Presentation/index.html) and open it in a browser. Use the arrow keys to navigate, **O** for the overview and **F** for fullscreen. Click an image to enlarge it.

On slide 9, scrub through the jump and play the captured stereo mix. Slide 35 includes the benchmark probes, measurements and replay input. The [PDF](Docs/Presentation/Strata.pdf) preserves the diagrams, results and reproduction steps.

The [public 0.2 snapshot](https://github.com/CodeByPeete/Strata/commit/ebc0c0a46846be6ef57258caffe10ebfc49a631e) matches the local build measured in the slides (`a6e4e3d`). Slide 21 separates the original prompt-to-response time from the later 0.2 development interval, which starts at creation of the Games directory. The [public 0.1 snapshot](https://github.com/CodeByPeete/Strata/commit/f59256780b2b93f12fb9740a7e07ca9d383690f0) preserves the engine code from local commit `bc95e0a`.

## The original benchmark

I ran a variation of [The Cherno's game engine experiment](https://www.youtube.com/watch?v=R_uf5OfMGio) to see what GPT-6.3 Astra could build from the same brief. I started with [his original document](https://gist.github.com/TheCherno/ccf5d7656c68423b22398d9474c7af5d), removed only the instruction to push to his GitHub repository, and gave Codex [the resulting brief](GameEngineDoc.md) with this prompt:

> Build me a 3D Game Engine using GameEngineDoc.md

When Codex asked for a name, I answered **Strata**. That was my only follow-up during the build. The run took **24 minutes and 46 seconds** from prompt submission to the final response, including the naming exchange. Three native Codex subagents worked on shading, simulation and the editor in parallel.

I used standard Codex in T3 Code on Omarchy (Arch Linux), with GPT-6.3 Astra set to **Ultra** reasoning effort, the default service tier and full workspace and system access. The video used GPT-6 Astra in the Codex CLI on Windows. The timing describes this run only, not a head-to-head speed comparison.

The repository includes the engine, desktop editor, standalone player, Skywatch Observatory sample, authoring tools, tests and build instructions. All 18 tests passed on Linux during the run. Windows, macOS and physical audio playback were unverified at that point. I added this note and sanitized the commit metadata for publication. The public snapshot preserves that run. The 0.2 features and games above were built after the original benchmark.

## Run a prebuilt package

Extract the entire archive. Open **StrataEditor.exe** on Windows or run `./StrataEditor` on Linux. The editor loads the adjacent `Sandbox` and uses its files for saves. Open **StrataPlayer.exe** or `./StrataPlayer` to play Skywatch Observatory directly. For an exported game, launch **Game.exe** or `./Game` in its folder. Keep the executable, project, compiled shaders, fonts and licenses together. A graphics driver and Vulkan loader supporting Vulkan 1.3 are required.

## Build from source

Use a 64-bit C++20 compiler, CMake 3.25 or newer, Vulkan loader development files and `glslc`. The editor test suite also needs Python 3.9 or newer. The first configure downloads hash-pinned libraries. No global installation of these libraries is needed. A compiler and shader compiler are only needed for engine builds.

- **Ubuntu 24.04** — install `build-essential cmake xorg-dev libvulkan-dev glslc python3`. GLFW uses X11 or XWayland by default. To also build Wayland support, install `libwayland-dev libxkbcommon-dev wayland-protocols` and pass `-DGLFW_BUILD_WAYLAND=ON`.
- **Windows** — use Visual Studio 2022 with Desktop development with C++ and the [Vulkan SDK](https://vulkan.lunarg.com/). Run the commands in a developer shell. Use the .exe suffix on executables.
- **macOS** — use Xcode command line tools and the Vulkan SDK with the Vulkan loader and [MoltenVK](https://github.com/KhronosGroup/MoltenVK/blob/main/Docs/MoltenVK_Runtime_UserGuide.md). The portability path requires Vulkan 1.3, timeline semaphores, synchronization2 and dynamic rendering. Native builds and distribution on Apple hardware still require verification. The game folder does not bundle a loader, MoltenVK, signing or notarization.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel 4
ctest --test-dir build -C Release --output-on-failure
./build/bin/StrataEditor
```

Open [the controls guide](Docs/Editor.md) for viewport navigation, placement, component editing and prefab creation. In a developer build, the default project is this repository's [Sandbox](Sandbox/Game.json). Make a fresh game with the following commands.

```sh
./build/bin/StrataEditor --new --project MyGame
./build/bin/StrataEditor --project MyGame
./build/bin/StrataEditor --project MyGame --check --export out/MyGame
./out/MyGame/Game
```

The **Export** button writes to a new directory under `Exports` beside the project, including current unsaved scene edits. CLI export uses the saved scene. Build on each target OS and architecture to produce its player. The player has no editor UI or scene-editing commands. See [automated authoring](Docs/Automation.md) for export scope, JSON patches, input replay and headless rendering.

## Engine map

| Area | Behavior |
| --- | --- |
| Scene | Stable numeric IDs, parent-relative transforms, whole-tree duplication and prefab instances. Right-handed, meters, Y up. |
| Graphics | GLFW and NVRHI over Vulkan. Frustum culling, instanced draws, deferred PBR, image-based lighting, tiled point and spot lights, four optional directional shadow cascades, PCSS, SSAO, fog, bloom and filmic tone mapping. |
| Models | Built-in shapes, glTF and GLB, metallic-roughness materials, normal maps, opaque, masked and blended surfaces. Node and skeletal animation with independent clocks and GPU skinning. |
| Simulation | Fixed 60 Hz updates. ReactPhysics3D boxes and spheres, triggers, raycasts and contact events. Lua 5.4 per entity with typed properties, seeded random streams, input and a resolution-independent HUD. |
| Audio and LAN | Miniaudio spatial playback and offline WAV export. Optional two-player ENet sessions with host simulation and up to 30 visual updates per second. |
| Tools | Dear ImGui and ImGuizmo. Drag-and-drop parenting, grouped undo, asset browsing, play on a copy, pause, single stepping, a frame profiler and standalone export. Stdio automation exposes 23 tools. |

Use trusted projects. Scripts run when checking, patching, playing or exporting a scene. Rigid bodies live on roots. Skywatch's bridge, waterfall and trees are decorative. The renderer supports up to eight directional and 256 local lights, and the first active directional light casts shadows. Blended primitives are sorted by center depth. The importer supports four skin weights per vertex and excludes morph targets, Draco and meshopt. LAN play assumes trusted peers, matching game files and a fixed entity roster. See the [rendering](Docs/Rendering.md) and [network](Docs/Networking.md) guides for limits.

## Verification and packaging

The default suite needs neither a display nor a GPU. Enable Vulkan readback tests and native window tests independently. On headless Linux install `mesa-vulkan-drivers vulkan-validationlayers xvfb xauth` and use the following commands.

```sh
cmake -S . -B build -DSTRATA_GPU_TESTS=ON -DSTRATA_WINDOW_TESTS=ON
cmake --build build --config Release --parallel 4
VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation xvfb-run -a -s "-screen 0 1680x1050x24" ctest --test-dir build -C Release --output-on-failure
cmake --install build --prefix out/Strata --config Release
```

For a player-only build pass `-DSTRATA_EDITOR=OFF -DBUILD_TESTING=OFF` to a separate build directory. The [test scene](Sandbox/Scenes/Observatory.scene.json) covers all component types, imported materials, lighting, playback and gameplay. Its [script](Sandbox/Scripts/Showcase.lua) exercises the Lua API. Tests run winning and reset paths through the four games, compare editor and exported player state, exercise ENet on loopback and validate offline audio. The Vulkan suite replays each game to its library cover and compares pixels with tolerance for driver differences.

The [Windows x64 release build](https://github.com/CodeByPeete/Strata/actions/runs/48934786320/job/150505366465) passed 52 tests using software Vulkan, including editor and player window tests. CI also extracted the ZIP, checked the editor and rendered each game after 120 simulation ticks. The software driver is only for CI and is not included in the ZIP.

The Linux test matrix includes Ubuntu 24.04 and the development host. Native macOS verification is outstanding. Upstream [NVRHI](https://github.com/NVIDIA-RTX/NVRHI) lists Windows and Linux as supported platforms. Physical audio devices, broad driver compatibility, and long-duration workloads need release testing.

Third-party notices ship under `Licenses` and `EditorAssets` in installed builds. See [sample credits](Sandbox/Credits.md) for the island assets and the Poly Haven environment.
