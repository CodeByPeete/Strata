# Strata editor

Select an entity in **Hierarchy** or click a visible mesh in the viewport. The eye toggles mesh visibility. Use **+** in Hierarchy to create an entity. Right-click a row to duplicate it, frame it, delete it, or save it as a prefab.

## Game library

Open **Games** or press **Ctrl+O**. Click a preview to edit that project, or **Play** to run a temporary copy immediately. Stop play and save or reload changes before switching. The library uses the bundled project directories. Make a separate copy before saving custom edits to a demo. Choose **Open Skywatch Observatory** to return to the sample.

![Four playable projects in the Strata game library](Games.png)

## Controls

| Input | Action |
| --- | --- |
| Right drag | Orbit around the focus point |
| Middle drag | Pan |
| Mouse wheel | Move toward or away from the focus point |
| Arrow keys over the viewport | Move the view |
| F or double-click a hierarchy row | Frame the selected entity |
| Home | Return to the primary camera |
| Q / W / E / R | Select / move / rotate / scale |
| Ctrl while dragging a gizmo | Snap translation by 0.5 units, rotation by 15 degrees, or scale by 0.1 |
| Ctrl+D / Delete | Duplicate / delete the selected entity |
| Ctrl+Z / Ctrl+Y | Undo / redo |
| Ctrl+S | Save the scene |
| F5 / Esc | Start / stop play |
| F3 | Toggle the frame profiler |
| F11 | Expand or restore the viewport |

Command also works for the Ctrl keyboard shortcuts on macOS. Use the magnet to keep snapping enabled. The **World** toggle switches between world and local axes for translation and rotation. Scale uses local axes.

## Parent and child entities

Drag a row onto another entity to make it a child. Drag it back onto the scene name or choose **Detach to scene** from the row menu to return it to the root. The disclosure arrow folds a branch. Searching temporarily opens the ancestors of matching entities.

**Reparenting preserves local values.** The child can move on screen because its new parent transforms its position, rotation and scale. For example, a child at X = 1 under a parent at X = 4 with X scale 2 appears at world X = 6. Set a child's position to zero to place it at the parent's origin. Position uses meters and rotation uses degrees. Scale multiplies dimensions along each local axis.

The Inspector shows the parent above **Local transform**. A child camera's target and a child light's direction also use the parent's coordinate system. **Match editor view** converts the world camera pose into that space. The viewport applies world translation through the parent, so dragging along world X can update more than one local position field.

Rigid bodies must be scene roots. Attach a visual mesh, camera or light beneath a moving body to follow it. Hierarchies support 32 levels including the root. A rejected drop leaves the scene and undo history intact. **Duplicate** and **Delete** affect the entire branch. Duplicates keep the original parent, shift one unit along the parent's X axis and leave the primary camera unchanged.

## Author a scene

1. Use **Inspector** to rename the selected entity, edit components or add new ones. Drag a numeric field to adjust it or Ctrl+click to type. Rotation uses degrees. Mesh tint and emission use linear RGB.
2. Select the scene name in Hierarchy or the globe in Inspector to set the environment, exposure, shadows, ambient occlusion, bloom and fog. Add a **Light** to an entity to choose a directional, point or spot source. See [rendering controls](Rendering.md).
3. To make the editor view the starting game view, select a camera, click **Match editor view** and check **Primary**.
4. Save the scene. **Play** runs a temporary copy. Pause with the toolbar button, or press Esc to return to the authored scene. **Console** shows recent status messages and errors.
5. Choose **Export** to write a standalone game to a new folder under the project's sibling `Exports` directory. The status bar shows its path.

## Inspect a running game

Use **Pause** and **Step** to advance one 1/60-second simulation tick at a time. **F3** plots up to 180 recent frame intervals and their 95th percentile. The CPU submission time measures the renderer call. The other counters show submitted geometry, culling, shadows, lights and bloom for the previous view. For synchronized offscreen timings see [frame.profile](Control.md).

Camera **Min aspect** preserves horizontal coverage on narrow displays by opening the vertical view. Set it to 1.7778 for a game composed for 16 by 9, or zero to keep vertical FOV fixed.

## Assets and prefabs

Copy models and their referenced textures, scripts, audio, or HDR files into the project directory. Click the refresh icon in **Assets** to rescan. Scroll horizontally with the wheel. Hover over a tile for its project-relative path.

- Double-click a glTF model or built-in shape to create an entity. Dragging its tile into the viewport does the same. Drop a mesh on the Inspector **Source** field to replace the selected mesh.
- Select an animated model and choose a **Clip**. Scrub **Time (s)** to preview an authored pose. Set speed and looping, then start **Play** to advance the animation. In Skywatch, try **Lighthouse → Gale**.
- Double-click a Lua script or audio clip to attach it to the selected entity. Double-click a Radiance HDR file to set the environment.
- In **Lua script**, click **Add script property**, type an identifier, choose Number, Boolean or Text, then edit its value. Replacing the script source clears its properties. See [script properties](Scripting.md#script-properties).
- A **Rigid body** can act as a non-blocking trigger. Dynamic bodies can toggle gravity, lock rotation and set angular velocity in radians per second. For an **Audio source**, enable **Spatial** and set near and far distances in meters.
- **Save as prefab** writes the selected entity and its descendants to a new file under `Prefabs/`. Double-click the tile to place an independent copy at the scene root with fresh IDs and the saved local transforms. Cameras in the new branch start with **Primary** off. Scene undo does not delete prefab files.

The **?** button opens a controls reference. At window sizes below 820 pixels wide or 490 pixels high, Strata automatically expands the viewport. Enlarge the window to restore the panels.
