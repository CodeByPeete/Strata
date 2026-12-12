# Strata scripting

Add a `Script` component to an entity and set its `Source` to a UTF-8 Lua file relative to the project root, such as `Scripts/Player.lua`. A script can expose either or both hooks below. The first parameter is the integer entity ID.

```lua
local speed = 3

function on_create(self)
    scene.set(self, "mesh", {source = "Cube", color = {0.05, 0.6, 0.9}})
end

function on_update(self, dt)
    local p = scene.get(self, "transform").position
    if input.down("Right") then p[1] = p[1] + speed * dt end
    if input.down("Left") then p[1] = p[1] - speed * dt end
    scene.set(self, "transform", {position = p})
end
```

[Showcase.lua](../Sandbox/Scripts/Showcase.lua) exercises the API with a dynamic orb. Use WASD to steer, Space to jump and R to reset. The demo plays a short chime on startup and each jump.

## Execution

* Each script instance owns a Lua 5.4 VM. Locals and globals belong to that instance. To share data, use scene components.
* Start runs the initial `on_create` hooks in ascending ID order. Each fixed 1/60-second tick runs `on_update` with elapsed seconds, advances physics, then synchronizes the audio components. A single frame contributes at most 250 ms of simulation time.
* A spawned entity is immediately available. Its script starts on the next tick. Changing a script's source starts a fresh instance. Destroying an entity invalidates its ID immediately. The current callback can finish, so return after destroying yourself.
* Source files and each VM's Lua allocations are limited to 16 MiB each. Each top-level chunk and hook has a one-million-instruction limit. Script errors propagate to the host with the source path. Restart the session after fixing the error.
* Scripts have base functions, `math`, `string`, `table` and `utf8`. Dynamic loading, OS and file access, debug, packages, coroutines, metatable access and protected calls are unavailable. Use trusted projects. These constraints do not isolate native code, asset processing or expensive library calls.

## Entities and components

| Function | Behavior |
| --- | --- |
| `scene.find(name)` | Returns the lowest matching ID, or `nil`. Names are case-sensitive. |
| `scene.entities()` | Returns an array of all current IDs in ascending order. |
| `scene.exists(id)` | Returns whether the entity is live. |
| `scene.create(name)` | Creates an entity with a default transform and returns its ID. |
| `scene.spawn(path)` | Instantiates a project-relative prefab with a fresh ID. |
| `scene.destroy(id)` | Returns true if an entity was removed. |
| `scene.get(id, component)` | Returns a table copy or `nil` for a missing optional component. |
| `scene.set(id, component, patch)` | Creates or updates a component, preserving omitted fields. Passing `nil` removes an optional component. Unknown fields and invalid values raise an error. |

Use the lowercase names below in Lua. Scene JSON uses PascalCase. Vectors are three-element arrays indexed from 1. Colors are linear RGB. Paths are relative to the project root.

| Component | Fields | Constraints |
| --- | --- | --- |
| `transform` | `position`, `rotation`, `scale` | Always present. Euler angles in degrees. Scale must be positive. |
| `mesh` | `source`, `color`, `metallic`, `roughness`, `emission`, `visible` | Use `Cube`, `Sphere`, `Cylinder` or a glTF path. Metallic and roughness range from 0 to 1. |
| `camera` | `target`, `fov`, `primary` | Target differs from position. Vertical FOV is in degrees. Only one camera may be primary. |
| `light` | `color`, `intensity`, `direction` | Use a nonzero direction and nonnegative intensity. |
| `body` | `dynamic`, `sphere`, `mass`, `friction`, `restitution`, `velocity` | JSON name is `RigidBody`. Mass in kilograms must be positive. Restitution ranges from 0 to 1. |
| `script` | `source` | A Lua source file. |
| `audio` | `source`, `volume`, `loop`, `play_on_start` | WAV, FLAC or MP3. Volume is a nonnegative linear gain. |

```lua
local orb = scene.spawn("Prefabs/Orb.prefab.json")
scene.set(orb, "transform", {position = {2, 4, 0}})
scene.set(orb, "body", {sphere = true, mass = 0.5, restitution = 0.65})
scene.impulse(orb, 1, 0, 0)
```

## Physics, audio and input

| Function | Behavior |
| --- | --- |
| `scene.impulse(id, x, y, z)` | Applies a world-space impulse at a dynamic body's center of mass, changing velocity by impulse divided by mass. |
| `scene.overlaps(a, b)` | Tests two live colliders at the last completed physics step. Returns false for missing colliders or before their first step. |
| `scene.play(id)` | Plays the entity's audio from the beginning. |
| `scene.stop(id)` | Stops its current voice. |
| `input.down(key)` | Reports whether a key is held. |
| `input.pressed(key)` | Reports a new press for one simulation tick, shared by every script, including a press released before the next tick. |

Pass a GLFW integer key code, uppercase letter, digit, or one of `Left`, `Right`, `Up`, `Down`, `Space`, `Enter`, `Escape`, `Tab`, `Shift` and `Control`. Shift and Control refer to the left-hand keys.

Physics uses a Y-up world and meters. A box collider has the dimensions of the transform's scale. A sphere's diameter is the largest scale axis. Colliders are centered at the entity origin, independently of mesh bounds. For physics bodies, keep each scale axis between 0.0001 and 1,000,000. Editing shape, dimensions, material, mass or dynamic state rebuilds the body and clears angular motion. The discrete solver can miss thin surfaces at high speeds.

Each audio component owns one non-spatial voice. If the audio device fails to open or the host requests silent mode, miniaudio still decodes and mixes offline. Missing or corrupt sources raise errors in both modes.
