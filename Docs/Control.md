# Stateful editor automation

Launch the editor in a dedicated process. A session owns one scene and one undo history. This does not connect to an open desktop window. Work on trusted projects because validation, simulation and export execute Lua. Both interfaces use standard input and output and open no network listener. Use absolute paths when starting from another working directory.

## Replay a serve

From the repository root, send one [JSON-RPC 2.0](https://www.jsonrpc.org/specification) request per line. This example starts a private Driftglass match, serves, runs for a second and reads the displayed labels. The project stays unchanged.

```sh
./build/bin/StrataEditor --project Games/Driftglass --rpc <<'RPC'
{"jsonrpc":"2.0","id":1,"method":"play.start","params":{"seed":73}}
{"jsonrpc":"2.0","id":2,"method":"play.step","params":{"ticks":60,"events":[{"Tick":0,"Key":32,"Down":true},{"Tick":1,"Key":32,"Down":false}]}}
{"jsonrpc":"2.0","id":3,"method":"hud.read"}
{"jsonrpc":"2.0","id":4,"method":"play.stop"}
RPC
```

Requests use named arguments. A single line can contain a batch array, processed in order. A notification omits the ID and gets no response. Each input line is limited to 4 MiB. Responses use the same ID. Diagnostics go to stderr. End the session by closing stdin. Unsaved changes disappear on exit.

## Tool reference

Call `rpc.discover` for JSON input schemas. The same 23 tools are available through the [Model Context Protocol tools interface](https://modelcontextprotocol.io/specification/2025-06-18/server/tools). Start with `--mcp` in place of `--rpc`, send `initialize` with protocol version `2025-06-18`, then `notifications/initialized`, `tools/list` and `tools/call`. This stdio implementation provides tools and ping. Text content contains a JSON result or a diagnostic with `isError` set.

| Methods | Contract |
| --- | --- |
| `project.info`, `project.check` | Read status or validate assets and two ticks on a copy. Status includes `dirty`, `canUndo`, `canRedo`, `selected`, `entities`, `playing` and `tick`. |
| `scene.get`, `entity.list`, `entity.get` | Return the current canonical scene, IDs and names optionally filtered by case-sensitive `name`, or one entity by `id`. During play these read the live copy. |
| `entity.create`, `entity.duplicate`, `entity.delete` | Create by `name`, copy a subtree by `id` or remove it. Creation and duplication return the new ID in `selected`. Duplicate cameras start inactive. |
| `entity.reparent` | Pass `id` and `parent`. Zero moves to the scene root. Values stay in local coordinates. |
| `prefab.save`, `prefab.spawn` | Save `id` and descendants to a new project-relative `path` ending in .prefab.json in an existing directory. Spawn by `path` and read the root ID from `selected`. Undo affects the scene. The file persists. |
| `scene.patch`, `edit.undo`, `edit.redo` | Pass an `operations` array of [JSON Patch edits](Automation.md#create-and-edit). Assert entity IDs before editing array positions. A validated batch occupies one of 64 undo slots. |
| `scene.save`, `scene.reload` | Save validates the scene and checks for external edits before replacing its file. Reload clears history and requires `discard: true` for dirty scenes. Use one writer per project. |
| `play.start`, `play.stop` | Start an offline copy with optional `seed` (1–2147483647), or discard the copy. Stop before editing, checking or exporting. |
| `play.step` | Pass `ticks` from 1 to 36000 and optional ordered `events` with zero-based Tick relative to this call, GLFW Key and boolean Down. Held keys persist between calls. A malformed batch advances zero ticks. A failing script ends the session's play copy. |
| `hud.read` | Inspect the command count and submitted text labels in draw order, including offscreen labels. |
| `frame.capture`, `frame.profile` | Require Vulkan. Set dimensions on startup with `--width` and `--height`. Save to a fresh .png `path` outside the project, or request 1–1000 `samples` of the same view. Profile returns median, p95 and max milliseconds for synchronized render plus wait after ten warmups. Neither call advances time. |
| `game.export` | Package the current authored state, including unsaved edits, under a new directory `path` outside the project. Outputs resolve against the process working directory. |

Protocol errors use −32700 for malformed JSON, −32600 for an invalid request, −32601 for an unknown method and −32602 for invalid arguments. A failed operation normally returns −32000. Check every response before issuing dependent edits. The [automated client](../Tests/Control.py) exercises failure handling, disk conflicts, replay and export.
