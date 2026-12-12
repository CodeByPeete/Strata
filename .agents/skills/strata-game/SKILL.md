---
name: strata-game
description: Create, modify, test and export Strata game projects through the editor CLI, Lua and scene JSON.
---

# Build a Strata game

Read [Automation](../../../Docs/Automation.md) and [Scripting](../../../Docs/Scripting.md). Read [Control](../../../Docs/Control.md) for a stateful JSON-RPC or MCP session. Use the native editor binary from the current checkout. Build it if missing. Use a new directory for new games and preserve existing user-authored files.

1. For a new game, run `build/bin/StrataEditor --new --project Games/Example`. For an existing game, inspect its manifest, then run `build/bin/StrataEditor --project Games/Example --inspect`. Substitute the actual project in all commands.
2. Author a primary camera, lights, meshes and any rigid bodies in the versioned scene. Write prefab JSON and Lua files inside the project first. Give entities distinct IDs. Use one controller with a local table of entities for board games. For a moving assembly, put the rigid body on the root and attach local meshes, lights and audio as children. Use the HUD from on_update for controls, score and transitions. Keep input polling in on_update and use input.pressed for one-shot actions.
3. Use a JSON Patch against the inspected representation. Assert IDs with test operations. Run `--patch` and `--check` with the project argument. For a new model copy both the mesh and referenced buffers and textures. Test the game using the CLI and the script API before changing engine code.
4. Replay key changes using `--simulate 180 --input events.json --render out/frame.png` and inspect stdout and the PNG. The output parent must exist. Set --seed for randomized runs. Use hud.read to assert labels and --audio-out to check the mix. Assert player-visible behavior, including the initial state, a successful interaction, loss or reset, and edge conditions. Keep reusable tests outside the game's asset tree.
5. Export to an unused sibling with `--export out/Example`. Launch the exported Game executable from another working directory and compare its final state with the same input. Provide the distribution folder, launch command and controls. Do not commit generated exports.
