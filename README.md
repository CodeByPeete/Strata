# Strata

**[View the interactive presentation](https://codebypeete.github.io/Strata/)** · [Download the PDF](https://codebypeete.github.io/Strata/Strata.pdf) · [Offline files](Docs/Presentation/)

Strata is a C++20 3D game engine with a desktop editor, a separate player, and command-line authoring. Open **Skywatch Observatory**, press **Play**, and steer the solar orb with **WASD**. **Space** jumps, **R** resets and **Esc** returns to the authored scene.

![Strata editor with the Skywatch Observatory scene](Docs/Editor.png)

## Inside Strata

The 36-slide technical talk follows a frame from player input to the final pixel. It covers the engine architecture, GPU captures, performance measurements and a comparison with The Cherno's Basalt walkthrough. Use the arrow keys to navigate, **O** for the slide overview and **F** for fullscreen.

The slides reference the original local commit `bc95e0a`. The [public snapshot](https://github.com/CodeByPeete/Strata/commit/f59256780b2b93f12fb9740a7e07ca9d383690f0) contains the same engine code. The slides time Git initialization to commit, while the benchmark below measures the full conversation.

## The benchmark

I ran a variation of [The Cherno's game engine experiment](https://www.youtube.com/watch?v=R_uf5OfMGio) to see what GPT-6.3 Astra could build from the same brief. I started with [his original document](https://gist.github.com/TheCherno/ccf5d7656c68423b22398d9474c7af5d), removed only the instruction to push to his GitHub repository, and gave Codex [the resulting brief](GameEngineDoc.md) with this prompt:

> Build me a 3D Game Engine using GameEngineDoc.md

When Codex asked for a name, I answered **Strata**. That was my only follow-up during the build. The run took **24 minutes and 46 seconds** from prompt submission to the final response, including the naming exchange. Three native Codex subagents worked on shading, simulation and the editor in parallel.

I used standard Codex in T3 Code on Omarchy (Arch Linux), with GPT-6.3 Astra set to **Ultra** reasoning effort, the default service tier and full workspace and system access. The video used GPT-6 Astra in the Codex CLI on Windows. The timing describes this run only, not a head-to-head speed comparison.

The repository includes the engine, desktop editor, standalone player, Skywatch Observatory sample, authoring tools, tests and build instructions. All 18 tests passed on Linux during the run. Windows, macOS and physical audio playback were unverified at that point. I added this note and sanitized the commit metadata for publication. The engine code is unchanged.

## Run a prebuilt package

Extract the entire archive and run `./StrataEditor` from its directory. The editor loads the adjacent `Sandbox` and uses its files for saves. `./StrataPlayer` runs the same game directly. For a game export, launch `./Game` in the exported folder. Keep the executable, project, compiled shaders and licenses together. A graphics driver and Vulkan loader supporting Vulkan 1.3 are required.

## Build from source

Use a 64-bit C++20 compiler, CMake 3.25 or newer, Vulkan loader development files and `glslc`. The first configure downloads hash-pinned libraries. No global installation of these libraries is needed. A compiler and shader compiler are only needed for engine builds.

- **Ubuntu 24.04** — install `build-essential cmake xorg-dev libvulkan-dev glslc`. GLFW uses X11 or XWayland by default. To also build Wayland support, install `libwayland-dev libxkbcommon-dev wayland-protocols` and pass `-DGLFW_BUILD_WAYLAND=ON`.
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
| Scene | Stable numeric entity IDs, optional components, JSON scenes and independent prefab instances. Right-handed, meters, Y up. |
| Graphics | GLFW and NVRHI over Vulkan. Deferred metallic-roughness PBR, image-based lighting with prefiltered Radiance HDR, a 2048² directional shadow map with filtered edges, SSAO, floating-point HDR, filmic tone mapping and edge smoothing. |
| Models | Built-in cube, cylinder and sphere. Static glTF 2.0 and GLB triangles, nested node transforms, embedded and external buffers and images, albedo, metallic-roughness and normal textures on UV0. Opaque and masked surfaces. |
| Simulation | ReactPhysics3D at 60 Hz with dynamic and static boxes and spheres. Lua 5.4 per entity, keyboard events and miniaudio playback. See the [scripting API](Docs/Scripting.md). |
| Tools | Dear ImGui and ImGuizmo with selection, world and local transforms, undo/redo, asset browsing, play on a copy, pause and export. |

Use trusted projects. Scripts run when checking, patching, playing or exporting a scene. Static import does not animate skeletons or morph targets, decode Draco or meshopt, or implement transparent blending. The renderer processes up to eight directional lights, with the first active light casting shadows. HDR panoramas are limited to 8192 × 4096. Physics uses authored primitive colliders, so the demo's bridge, waterfall and trees are decorative. Audio voices are non-spatial.

## Verification and packaging

The default suite needs neither a display nor a GPU. Enable Vulkan readback tests and native window tests independently. On headless Linux install `mesa-vulkan-drivers vulkan-validationlayers xvfb xauth` and use the following commands.

```sh
cmake -S . -B build -DSTRATA_GPU_TESTS=ON -DSTRATA_WINDOW_TESTS=ON
cmake --build build --config Release --parallel 4
VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation xvfb-run -a -s "-screen 0 1680x1050x24" ctest --test-dir build -C Release --output-on-failure
cmake --install build --prefix out/Strata --config Release
```

For a player-only build pass `-DSTRATA_EDITOR=OFF -DBUILD_TESTING=OFF` to a separate build directory. The [test scene](Sandbox/Scenes/Observatory.scene.json) covers all component types, imported materials, lighting, playback and gameplay. Its [script](Sandbox/Scripts/Showcase.lua) exercises the Lua API. The automation suite also compares editor and exported player state without access to the original project.

This is an initial implementation. The Linux test matrix includes Ubuntu 24.04 and the development host. Windows and macOS have build configurations and CI jobs, with native verification outstanding. Upstream [NVRHI](https://github.com/NVIDIA-RTX/NVRHI) lists Windows and Linux as supported platforms. Physical audio devices, broad driver compatibility, and long-duration workloads need release testing.

Third-party notices ship under `Licenses` and `EditorAssets` in installed builds. See [sample credits](Sandbox/Credits.md) for the island assets and the Poly Haven environment.
