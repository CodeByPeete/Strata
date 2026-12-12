---
name: strata-validation
description: Validate Strata graphics, editor behavior, scene data, and distributable players on a desktop or headless Linux machine.
---

# Verify Strata

Use the [build instructions](../../../README.md). Keep developer builds, sanitizer builds and release packages separate.

- Configure a release build with `-DSTRATA_GPU_TESTS=ON -DSTRATA_WINDOW_TESTS=ON` where a Vulkan device and display are available. With no Linux desktop, use Xvfb for GLFW and Mesa Lavapipe for a software Vulkan implementation. Enable the Khronos validation layer. Treat validation errors in the test log as failures.
- Run all CTest groups. The Editor test injects mouse and key events into ImGui. GPU compares rendered pixels for different light, camera and environment settings. The Authoring test compares a simulated game and its export. Gallery replays each game and compares a HUD-free 544 × 306 frame with its library cover. Investigate image differences before updating reference images. Control checks JSON-RPC and MCP state. Network exercises ENet loopback, disconnects and clip replication. Extend the group covering the change.
- Render the test scene with `build/bin/StrataEditor --check --render build/review.png --width 1440 --height 900`. Inspect the PNG for clipping, shadow acne, incorrect normals, color transfer and missing materials. In the GUI check selection, gizmo drag, grouped undo, save/reload, play, pause, single step, stop, reparent, resize, open a game from the library and export.
- For C++ lifetime or input changes, configure a separate Debug build on GCC or Clang using `-fsanitize=address,undefined -fno-omit-frame-pointer` in the C and C++ flags and `-fsanitize=address,undefined` in the executable linker flags. Run CTest with `UBSAN_OPTIONS=halt_on_error=1`.
- Stage with `cmake --install build --prefix out/Strata --config Release`. Test the installed editor's own project, export to a fresh directory, and run the export with `--simulate 120` and then `--frames 8 --mute`. Confirm that editor assets and authoring commands are absent in the game. Review notices and platform runtime requirements before distribution.
