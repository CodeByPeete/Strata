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
* Before loading a chunk, Strata seeds its Lua random stream with the session seed and entity ID. Use `--seed N` (1–2147483647, default 1) to vary runs. Calling `math.randomseed()` yourself can break replay. Floating-point physics can differ between machines.
* Start runs the initial `on_create` hooks in ascending ID order. Each fixed 1/60-second tick runs `on_update` with elapsed seconds, advances physics and animation, then synchronizes the audio components. A single frame contributes at most 250 ms of simulation time.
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
| `scene.spawn(path)` | Instantiates a project-relative prefab tree with fresh IDs and returns the root ID. |
| `scene.duplicate(id)` | Copies a subtree with the same parent and local transform. Cameras in the copy start inactive. Returns the new root ID. |
| `scene.parent(id)`, `scene.children(id)` | Get a parent ID or nil, or a list of direct children sorted by ID. |
| `scene.reparent(id, parent)` | Keep local coordinates when attaching to a parent. Pass nil to detach. Cycles, missing parents, child rigid bodies and chains deeper than 32 entities are rejected. |
| `scene.world_position(id)` | Resolve the origin through the parent transforms in world space. |
| `scene.destroy(id)` | Removes the entity and all its descendants immediately. Returns true if the root existed. |
| `scene.get(id, component)` | Returns a table copy or `nil` for a missing optional component. |
| `scene.set(id, component, patch)` | Creates or updates a component, preserving omitted fields. Passing `nil` removes an optional component. Unknown fields and invalid values raise an error. |

Transform fields, camera targets and light directions are relative to the parent. Rigid bodies must be roots. Attach visible parts and sound sources as children.

Use the lowercase names below in Lua. Scene JSON uses PascalCase. Vectors are three-element arrays indexed from 1. Colors are linear RGB. Paths are relative to the project root.

| Component | Fields | Constraints |
| --- | --- | --- |
| `transform` | `position`, `rotation`, `scale` | Always present. Euler angles in degrees. Scale must be positive. |
| `mesh` | `source`, `color`, `metallic`, `roughness`, `emission`, `visible`, `animation`, `animation_time`, `animation_speed`, `animation_loop` | Use `Cube`, `Sphere`, `Cylinder` or a glTF path. Metallic and roughness range from 0 to 1. Animation uses a clip name and a clock in seconds. See [playback and skinning](Rendering.md). |
| `camera` | `target`, `fov`, `primary`, `min_aspect` | Target differs from position. Vertical FOV is in degrees. Only one camera may be primary. MinAspect (0 to 8, default 0) keeps a minimum horizontal view on narrow displays. Use 1.7778 to frame a 16 by 9 game. |
| `light` | `type`, `color`, `intensity`, `direction`, `range`, `inner_angle`, `outer_angle` | `"Directional"` (default), `"Point"` or `"Spot"`. Use a nonzero direction relative to the parent for directional and spot lights. Set nonnegative intensity, positive range in meters and cone half angles in degrees with 0 ≤ inner < outer < 90. See [lighting](Rendering.md). |
| `body` | `dynamic`, `sphere`, `mass`, `friction`, `restitution`, `velocity`, `angular_velocity`, `gravity`, `trigger`, `lock_rotation` | JSON name is `RigidBody`. Mass in kilograms must be positive. Restitution ranges from 0 to 1. Gravity defaults on, trigger and rotation lock off. |
| `script` | `source`, `properties` | A Lua source file and per-instance numbers, strings and booleans. |
| `audio` | `source`, `volume`, `loop`, `play_on_start`, `spatial`, `min_distance`, `max_distance` | WAV, FLAC or MP3. Volume is a nonnegative linear gain. Distances satisfy 0 < min < max. |

```lua
local orb = scene.spawn("Prefabs/Orb.prefab.json")
scene.set(orb, "transform", {position = {2, 4, 0}})
scene.set(orb, "body", {sphere = true, mass = 0.5, restitution = 0.65})
scene.impulse(orb, 1, 0, 0)
```

## Script properties

In the inspector use **Lua script → Add script property** to configure each instance. For example, two entities sharing the same file can steer at different speeds. The equivalent version 1 scene data looks like this.

```json
{"Script":{"Source":"Scripts/Player.lua","Properties":{"speed":3.5,"enabled":true,"team":"Blue"}}}
```

```lua
local options = scene.get(self, "script").properties
if options.enabled then
    scene.set(self, "body", {velocity = {options.speed, 0, 0}})
end
scene.set(self, "script", {properties = {enabled = false}})
```

A properties patch merges keys and preserves their types. Changing the source starts a fresh property set and script instance. Each instance allows up to 128 keys. Use 1–64 ASCII letters, digits or underscores and start with a letter or underscore. Numbers must be finite. Strings cannot contain null bytes.

## Physics, audio and input

| Function | Behavior |
| --- | --- |
| `scene.impulse(id, x, y, z)` | Applies a world-space impulse at a dynamic body's center of mass, changing velocity by impulse divided by mass. |
| `scene.overlaps(a, b)` | Tests two live colliders at the last completed physics step. Returns false for missing colliders or before their first step. |
| `scene.contacts(id)` | Returns live touching IDs in ascending order, including triggers. A live entity without a body returns an empty list. |
| `scene.entered(a, b)` | True if two live bodies began touching in the last solver step. |
| `scene.exited(a, b)` | True if the last solver step reported separation or removal. Keep the old ID and check `scene.exists` before reading a component. |
| `scene.raycast(from, to, ignoreID, includeTriggers)` | Returns the nearest hit table with `id`, `point`, `normal` and `fraction`, or `nil`. The two world-space positions define a finite segment. The final arguments default to `nil` and `false`. |
| `scene.play(id)` | Plays the entity's audio from the beginning. |
| `scene.stop(id)` | Stops its current voice. |
| `input.down(key)` | Reports whether a key is held. |
| `input.pressed(key)` | Reports a new press for one simulation tick, shared by every script, including a press released before the next tick. |
| `input.connected()` | True on a [LAN host](Networking.md) while a guest owns the arrow keys. False for single-player and input replay. |

Pass a GLFW integer key code, uppercase letter, digit, or one of `Left`, `Right`, `Up`, `Down`, `Space`, `Enter`, `Escape`, `Tab`, `Shift` and `Control`. Shift and Control refer to the left-hand keys.

Physics uses a Y-up world and meters. A box collider has the dimensions of the transform's scale. A sphere's diameter is the largest scale axis. Colliders are centered at the entity origin, independently of mesh bounds. For physics bodies, keep each scale axis between 0.0001 and 1,000,000. Velocities use world-space m/s and angular velocities use rad/s. Shape, dimensions, material, mass and motion flags rebuild the body with its current velocities. Clear angular velocity when enabling `lock_rotation`. The discrete solver can miss thin surfaces at high speeds.

Triggers report overlap events without pushing other bodies. At least one collider in a pair should be dynamic. Contacts reflect the solver's last detection phase. Raycasts use the resulting body poses. Both are empty before the first physics step. The solver processes script edits after callbacks finish. A ray that begins inside a collider can miss that collider.

```lua
local p = scene.get(self, "transform").position
local hit = scene.raycast(p, {p[1], p[2] - 0.55, p[3]}, self)
if hit and hit.normal[2] > 0.7 and input.pressed("Space") then
    scene.impulse(self, 0, 4, 0)
end
```

Each audio component owns a voice. Spatialization defaults off. Enable **Spatial** to pan against the primary camera, including vertical views. Gain falls linearly from full at the near distance (default 1 m) to silent at the far distance (default 30 m). The default scene camera applies if there is no primary camera. If the audio device fails to open or the host requests silent mode, miniaudio still decodes and mixes offline. Missing or corrupt sources raise errors in both modes. See [offline capture](Automation.md#capture-the-mix).

## Game HUD

Submit shapes and labels from Lua. The canvas is cleared before each script pass. Draw in `on_create` for the startup frame and again in `on_update` for each tick. The last completed canvas persists between ticks and while the editor is paused. It is omitted from scene files. The standalone player, editor play view and headless simulation captures share the same Vulkan pass.

Coordinates use a centered 1280 × 720 canvas fitted uniformly to the output, with the origin at top left and positive Y downward. Draw order follows script execution. HUD colors are display-space sRGB triples or RGBA quadruples with values in [0,1]. Alpha is straight. Each scene can submit up to 2,048 commands and 16,384 text bytes per pass.

```lua
hud.rect(32, 32, 260, 74, {0.05, 0.1, 0.19, 0.94}, 12)
hud.circle(62, 69, 10, {1, 0.69, 0.2})
hud.line(87, 50, 87, 88, 2, {0.42, 0.55, 0.8})
hud.text(268, 48, 34, "GEARS   3 / 9", {1, 1, 1}, "right")
```

| Call | Geometry |
| --- | --- |
| `hud.rect(x,y,w,h,color[,radius])` | Top left, dimensions and optional corner radius. |
| `hud.circle(x,y,radius,color)` | Center and radius. |
| `hud.line(x1,y1,x2,y2,width,color)` | Endpoints and stroke width. |
| `hud.text(x,y,size,text,color[,align])` | Anchor X, top Y and size 1–512. Alignment is left (default), center or right. Use line breaks for multiple lines. The built-in Inter atlas covers printable ASCII and Latin-1. Other glyphs use a question mark. |

## Physics pause

`scene.pause_physics(true)` holds the solver until a script passes `false`. Scripts, animation clocks, audio and HUD drawing continue. The last call in script order governs the solver after that pass. Contact and trigger events describe the last completed physics step, including while frozen. Consume them once on resume. Use the editor's toolbar pause to stop the whole simulation. See [Driftglass](../Games/Driftglass/Credits.md) for a playable example.
