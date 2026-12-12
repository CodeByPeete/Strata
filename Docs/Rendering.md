# Strata rendering

The editor, exported game and headless captures use the same NVRHI Vulkan renderer. To inspect the lighting and animation in the sample, select **Lighthouse**, choose **Breeze** or **Gale** under **Clip**, and drag **Time (s)**. Select **Beacon** to adjust the pool of light around the lantern. **Sky** controls the background independently of the environment reflections.

## Lights

The Light inspector exposes three types. A light's color is linear RGB. Position comes from its world transform. Direction is relative to the parent, independently of the light entity's own mesh rotation. A root light uses world coordinates. Old scenes default to directional lights.

| JSON field | Default | Meaning |
| --- | --- | --- |
| Type | Directional | Directional, Point or Spot |
| Color | [1, 1, 1] | Nonnegative RGB multiplier |
| Intensity | 4 | Nonnegative radiance multiplier for a sun, inverse-square intensity for a local light |
| Direction | [-0.5, -1, -0.3] | Nonzero emission direction for sun and spot |
| Range | 10 | Positive local cutoff in meters |
| InnerAngle, OuterAngle | 20, 30 | Spot half angles in degrees, 0 ≤ inner < outer < 90 |

Local lights attenuate by inverse square with a 10 cm minimum distance and a smooth range window. Spot falloff uses the cosine of the cone angles. The CPU conservatively projects each local light's range onto a grid of 32 × 32 pixel tiles. The lighting pass visits only the bits set in its tile, then rejects pixels outside range. Up to eight active directional lights and 256 active local lights intersecting the camera volume contribute in ascending entity ID order. Keep lights tightly ranged to limit work in overlapping tiles.

The first active directional light casts shadows. Local lights are unshadowed. An opaque draw and its shadow draw use the same animated vertex transform, base alpha, texture coordinates and mask cutoff.

## Environment

The **Scene environment** inspector controls the following optional settings. All defaults preserve the original single-map lighting path.

| Field | Default | Effect |
| --- | --- | --- |
| Cascades | false | Extend a 2048² directional map into a 4096² atlas of four nested 2048² maps. Each covers three times the width of the previous map. |
| ShadowSoftness | 0 | Zero selects weighted 3 × 3 bilinear PCF. Positive values through 0.1 select PCSS. Start around 0.025. |
| Bloom | 0 | Linear HDR contribution from the bloom chain. Zero skips the passes and releases their targets. Try 0.15 on emissive accents. |
| BloomThreshold | 1 | Linear brightness cutoff with a soft knee. Zero allows the entire frame to glow. |
| FogDensity | 0 | Exponential extinction coefficient in inverse meters. At distance d the surface contribution is exp(−density × d). |
| FogColor | [0.45, 0.55, 0.75] | Linear fog radiance. Fog applies to geometry, leaving the sky and HUD intact. |

Each shadow level snaps the camera focus to its own texel grid. A transition band blends neighboring levels and keeps filter taps inside their atlas tiles. PCSS estimates blocker distance using 16 depth samples and then averages 16 bilinear comparisons with a radius of 1.25 to 12 texels. Enable cascades when shadows must reach beyond the focus area. The D32 atlas costs 64 MiB in place of a single 16 MiB map.

The deferred passes store base color and metalness, world normal and roughness, emission and depth. Lighting reconstructs world position, combines GGX direct lighting with prefiltered HDR reflections and applies depth-aware ambient occlusion to indirect light. Fog precedes bloom. Up to five downsampled RGBA16F levels use a 13-tap filter. Tent upsampling mixes the filtered scales, followed by exposure, filmic tone mapping, sRGB encoding and edge smoothing. The game HUD draws last.

## Transparent surfaces

glTF `OPAQUE` and `MASK` primitives write the deferred buffers. Set a material's `alphaMode` to `BLEND` for the forward pass between lighting and bloom. Its opacity is base color alpha multiplied by texture alpha. The faces of the lighthouse lantern demonstrate this path. For a reusable example, add `Models/Glass.glb` from the Sandbox. It is a one-meter square with 50% opacity, facing positive Z.

The forward pass shares the vertex transforms, normal maps, metallic and roughness inputs, tiled lighting, GGX BRDF, directional shadow filters, environment and fog with opaque shading. It tests against opaque depth and keeps depth writes off. Straight alpha blends linear HDR colors before tone mapping. Transparent surfaces receive shadows, skip screen-space occlusion and do not cast shadows. Set `doubleSided` for a sheet visible from both sides.

The renderer sorts transparent primitive instances back to front using the view depth of their transformed bounds centers. Equal depths keep scene order. Consecutive instances of the same part can share an indexed draw. Intersecting surfaces and overlapping triangles inside one primitive can still sort incorrectly. Split layered glass into separate primitives. This path models opacity only and omits refraction and volumetric absorption.

## Imported animation

The glTF 2.0 and GLB importer supports node translation, rotation and scale channels. STEP holds a key, LINEAR uses shortest-path quaternion interpolation for rotations, and CUBICSPLINE evaluates Hermite tangents in seconds. Cloth and characters can use four joint influences per vertex with JOINTS_0 and WEIGHTS_0. The importer validates joint indices and normalizes nonnegative weights. Assets using additional influence sets, animated morph weights, sparse accessors, Draco or meshopt need conversion.

Each mesh has an independent playhead. The scene stores `Animation` (clip name or empty for rest pose), `AnimationTime` (seconds), `AnimationSpeed` (default 1, negative for reverse, zero to hold) and `AnimationLoop` (default true). Unnamed clips receive a name such as **Clip 1**. The inspector shows the imported names. Changing the mesh source resets playback. The CLI rejects unknown clip names during project checks and export.

```lua
local tower = scene.find("Lighthouse")
scene.set(tower, "mesh", {
    animation = "Gale",
    animation_time = 0,
    animation_speed = 1.25,
    animation_loop = true
})
```

The simulation advances the clock after physics at 60 Hz. The playhead stores elapsed seconds. Sampling wraps looping clips in both directions and clamps one-shots to their endpoints. To restart a clip or jump between clips, set the time explicitly. Mesh animation affects rendering and editor picking. Physics still uses authored primitive colliders.

At draw time the renderer samples the hierarchy parent first, multiplies each joint's world matrix by its inverse bind matrix, and uploads a shared matrix buffer. Each visible skinned entity references its own palette, including when several poses share one instanced draw. A frame accepts up to 1,048,576 joint matrices. A conservative union of transformed bounds keeps moving vertices in the visibility test. The editor performs CPU ray tests against the same pose.

## Measuring submission cost

```sh
cmake --build build --config Release --target RenderBenchmark --parallel 4
./build/bin/RenderBenchmark Sandbox build/bin/Shaders
```

Run a Release build with validation disabled for timing. The optional target reports JSON for Skywatch, 5,000 colored cubes, the same grid with 128 local lights, and a closer camera that culls part of the grid. It discards 60 warm-up frames and records 240 frames per configuration at 1920 × 1080. The steady-clock interval includes render submission, device completion and NVRHI garbage collection. It excludes presentation, readback, simulation and editor UI. Use the same hardware, drivers and workload for comparisons.

One Linux Release run used GCC 16.2.1, a Core Ultra 5 250KF Plus and a GeForce RTX 3060 Ti with driver 620.73.04. Each frame waited for the device to finish. These timings describe that run only.

| Scene | Visible / culled | Camera / shadow draws | Visible triangles | Local lights | Median ms | P95 ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Skywatch | 41 / 0 | 41 / 40 | 15,764 | 2 | 0.971 | 1.441 |
| Grid | 5,000 / 0 | 1 / 1 | 60,000 | 0 | 1.547 | 1.639 |
| LitGrid | 5,000 / 0 | 1 / 1 | 60,000 | 128 | 1.752 | 1.835 |
| CloseGrid | 1,792 / 3,208 | 1 / 1 | 21,504 | 112 | 2.122 | 2.226 |

Moving closer reduced the camera-visible triangle count and increased frame time. More pixels fall within each light's projected range, and all 5,000 cubes still contribute to the shadow map. To isolate either cost, repeat a camera pose with the corresponding feature disabled.

Draw statistics count primitive instances. One shared opaque part with a thousand different transforms and tints needs one indexed draw in each view where it appears. Camera and shadow visibility are independent. Offscreen objects can still cast visible shadows. DrawCalls counts the geometry and forward passes, ShadowDrawCalls sums all shadow levels and Triangles counts camera-visible triangles. Fullscreen passes and HUD commands are excluded from those counters.
