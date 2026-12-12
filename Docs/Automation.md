# Author games from the command line

Use `StrataEditor` in the installed directory, or `build/bin/StrataEditor` after building. Commands below work without a display. Only `--render` needs a Vulkan device. All input paths after `--scene` and component asset paths resolve against the project root. Other command arguments use the caller's working directory. Successful commands exit with code 0. Errors and Lua `print` output go to stderr.

For a persistent session use the [JSON-RPC and MCP tools](Control.md) to edit, undo, step a game, capture a frame and inspect HUD text without restarting the editor.

## Create and edit

```sh
./build/bin/StrataEditor --new --project Jump
./build/bin/StrataEditor --project Jump --inspect > before.json
```

A project is a directory containing `Game.json` with a `Scene` path. A version 1 scene has a name, optional environment and an array of entities. Each entity has a unique positive integer `ID` below 4294967295, a nonempty `Name`, a transform and optional components. Missing transform fields default to position and rotation zero, scale one. Omit optional components to remove them. Each optional `Parent` is a stable entity ID. Zero or omission makes a root. Children use local transforms. Keep rigid bodies on roots. A prefab uses an entity object without ID or Parent and may contain a `Children` array of nested prefab objects. The loader assigns fresh IDs and validates the whole tree before inserting any nodes. Use the [sample](../Sandbox/Scenes/Observatory.scene.json) and [component fields](Scripting.md) as references.

Write Lua files and assets into the project. Scripts use snake_case. Scene fields use PascalCase, such as `PlayOnStart` and `RigidBody`. Primitive meshes use absolute material controls. Imported meshes multiply the authored glTF base color, roughness and metallic factors by their component values, defaulting to neutral multipliers. Emission is additive.

`--inspect` writes canonical JSON to stdout with defaults expanded and entities ordered by ID. Apply RFC 6902 operations against that representation. Array offsets are zero-based. Use a test operation on the ID before changing an entity. For example, save this as `edit.json` beside the project directory.

```json
[
  { "op": "test", "path": "/Entities/2/ID", "value": 3 },
  { "op": "replace", "path": "/Entities/2/Name", "value": "Amber" },
  { "op": "replace", "path": "/Entities/2/Mesh/Source", "value": "Sphere" },
  { "op": "replace", "path": "/Entities/2/Mesh/Color", "value": [1, 0.31, 0.04] },
  { "op": "add", "path": "/Entities/2/RigidBody", "value": { "Sphere": true } },
  { "op": "add", "path": "/Entities/-", "value": {
    "ID": 4, "Name": "Floor",
    "Transform": { "Position": [0,-0.65,0], "Scale": [8,0.2,8] },
    "Mesh": { "Color": [0.2,0.28,0.3] }, "RigidBody": { "Dynamic": false }
  }}
]
```

```sh
./build/bin/StrataEditor --project Jump --patch edit.json --inspect
./build/bin/StrataEditor --project Jump --check
./build/bin/StrataEditor --project Jump --simulate 120 --render settled.png > result.json
```

`--patch` checks the modified scene before replacing the scene file. `--check` validates asset loading, starts a copy, runs two 60 Hz ticks and validates again. Neither command modifies the live session of an open editor. Save or discard unsaved UI changes before a file edit and then use **File → Reload scene**.

## Replay input

`--simulate N` runs exactly N fixed ticks in a fresh session with offline audio and emits the final scene. The simulation never writes back its runtime state. Set `--seed 73` to choose a repeatable stream for each Lua instance. Replay the same scene, input file and seed together. An optional `--input` file supplies events in ascending tick order. Ticks start at zero and the event is delivered before that tick's update. Use GLFW integer key codes. This example holds D for 30 ticks and taps Space.

```json
[
  { "Tick": 0, "Key": 68, "Down": true },
  { "Tick": 5, "Key": 32, "Down": true },
  { "Tick": 6, "Key": 32, "Down": false },
  { "Tick": 30, "Key": 68, "Down": false }
]
```

```sh
./build/bin/StrataEditor --project Sandbox --simulate 60 --input keys.json --render sky.png --width 1280 --height 800 > state.json
```

Use `--frames N --mute` without other headless commands to run a bounded desktop smoke test. These are rendered frames at real wall-clock intervals. Use `--simulate` for repeatable test inputs.

## Capture the mix

The editor and standalone player can stream a simulation to a stereo PCM WAV file. The output contains 800 frames per tick at 48 kHz, with signed 16-bit samples clipped at full scale. A scene without voices produces the same duration of silence. This uses the offline mixer even when a physical device is available.

```sh
./build/bin/StrataEditor --project Sandbox --simulate 60 --input keys.json --audio-out mix.wav > state.json
```

Choose a regular `.wav` destination outside the project. Its parent directory must exist. Capture requires `--simulate` and rejects recordings beyond the 32-bit RIFF size limit. Samples stream to a sibling temporary file. The final rename occurs only after every tick and write succeeds. A script error during simulation preserves the previous recording.

## Export and verify

```sh
./build/bin/StrataEditor --project Jump --export out/Jump
./out/Jump/Game --simulate 120 > exported.json
```

Choose a new directory outside the project. The editor stages a runtime, compiled shaders, licenses, a manifest and the active scene. It walks the project for supported assets, including dynamically loaded scripts and prefabs. Keep the project dedicated to game content. All .glb, .gltf, .bin, .png, .jpg, .jpeg, .bmp, .tga, .hdr, .wav, .flac, .mp3, .lua and .prefab.json files can ship, even unused ones. Include attribution as Credits.md, Credits.txt, LICENSE or LICENSE.txt. Hidden directories and files, CMake build folders and node_modules are skipped. Symlinks are unsupported. The staged game must pass asset validation and a simulation tick before publication. Test the exported game through each gameplay path that loads more assets.
