# Strata development

Read [GameEngineDoc.md](GameEngineDoc.md) and [README.md](README.md) first. Work inside the repository. Do not inspect neighboring checkouts or use local code outside the workspace as a reference. Use the existing CMake dependency declarations and official upstream documentation. Keep generated files in ignored build or output directories.

## Build and verification

1. Configure with `cmake -S . -B build -DCMAKE_BUILD_TYPE=Release`. Build with `cmake --build build --config Release --parallel 4`. CMake downloads and verifies library sources. Use `build/bin` for executables.
2. Run `ctest --test-dir build -C Release --output-on-failure`. Add regression tests for new behavior and invalid input, including a failure-path assertion for each change that writes files. Never disable a test to make the suite green.
3. For renderer, editor, presentation or packaging work, follow [the validation skill](.agents/skills/strata-validation/SKILL.md). For building a game, use [the authoring skill](.agents/skills/strata-game/SKILL.md). Keep copies of games and scratch exports outside the source project.
4. Before committing, review the complete staged diff, run `git diff --cached --check`, fix findings and rerun affected tests. Include changes to component documentation, examples, CMake and notices when applicable. State which OS, GPU and audio paths were actually tested.

## Code conventions

Use the naming in [Hazel's engineering guide](https://docs.hazelengine.com/HazelForEngineers/DeveloperGuide#naming) and [Scene.h](Engine/Scene/Scene.h). Use tabs with width four, opening braces on their own lines, `#pragma once`, and the Strata namespace. Use PascalCase for types, functions and public data, camelCase for parameters and locals, `m_` for private fields and `s_` for mutable static data. Use short single-purpose functions. Prefer explicit ownership, RAII and typed errors to globals or unchecked return codes. Keep third-party headers out of public interfaces where possible.

## Architecture contracts

- Keep runtime logic in the static StrataCore library. ImGui, ImGuizmo, authoring, export and the editor layout stay out of StrataPlayer. Test `-DSTRATA_EDITOR=OFF` for changes to target boundaries. Pin new dependency archives by SHA-256 and stage their license files.
- Keep scene IDs stable and positive. Treat an entity pointer as invalid after deletion, undo, reload, or replacing a scene. Validate a candidate before publishing it. Use project-relative paths and ResolveAsset for all asset lookups. Save via the atomic writer. Keep validation errors actionable and stdout machine-readable.
- A component change touches the type, serialization and validation, editor, Lua API, sample scene, tests and docs. Keep schema versions explicit. Run script callbacks on a stable ID roster at 60 Hz. Keep physics state, seeded script streams and HUD commands scoped to the current play session. Use WorldMatrix for world-space queries. Keep bodies on roots and preserve local transforms when changing parents. Update snapshot codecs, tests and protocol version together for changes to replicated fields.
- Use right-handed GLM coordinates, +Y up, meters, degrees for authored Euler angles and [0,1] clip depth. NVRHI handles Vulkan's viewport flip. Keep uniform and push-constant layouts in sync with GLSL. Linear colors stay linear until tone mapping. An output texture returns to its tracked initial state.
- Keep sky, lighting, mesh loading, image readback and presentation functional without sharing editor-only dependencies. Validate with both a real surface and offscreen output when available.
