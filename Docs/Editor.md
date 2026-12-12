# Strata editor

Select an entity in **Hierarchy** or click a visible mesh in the viewport. The eye toggles mesh visibility. Use **+** in Hierarchy to create an entity. Right-click a row to duplicate it, frame it, delete it, or save it as a prefab.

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
| F11 | Expand or restore the viewport |

Command also works for the Ctrl keyboard shortcuts on macOS. Use the magnet to keep snapping enabled. The **World** toggle switches between world and local axes for translation and rotation. Scale uses local axes.

## Author a scene

1. Use **Inspector** to rename the selected entity, edit components or add new ones. Drag a numeric field to adjust it or Ctrl+click to type. Rotation uses degrees. Mesh tint and emission use linear RGB.
2. Select the scene name in Hierarchy or the globe in Inspector to set the environment, exposure, shadows and ambient occlusion.
3. To make the editor view the starting game view, select a camera, click **Match editor view** and check **Primary**.
4. Save the scene. **Play** runs a temporary copy. Pause with the toolbar button, or press Esc to return to the authored scene. **Console** shows recent status messages and errors.
5. Choose **Export** to write a standalone game to a new folder under the project's sibling `Exports` directory. The status bar shows its path.

## Assets and prefabs

Copy models and their referenced textures, scripts, audio, or HDR files into the project directory. Click the refresh icon in **Assets** to rescan. Scroll horizontally with the wheel. Hover over a tile for its project-relative path.

- Double-click a glTF model or built-in shape to create an entity. Dragging its tile into the viewport does the same. Drop a mesh on the Inspector **Source** field to replace the selected mesh.
- Double-click a Lua script or audio clip to attach it to the selected entity. Double-click a Radiance HDR file to set the environment.
- **Save as prefab** writes the entity to a new file under `Prefabs/`. Double-click the new tile to instantiate a copy with its saved transform. Prefab instances are independent. Scene undo does not delete prefab files.

The **?** button opens a controls reference. At window sizes below 820 pixels wide or 490 pixels high, Strata automatically expands the viewport. Enlarge the window to restore the panels.
