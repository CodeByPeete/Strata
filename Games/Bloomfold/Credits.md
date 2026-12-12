# Bloomfold

Guide Pip through nine gardens. Land once on each stepping stone and save the golden sun for the last hop. A blossom marks every stone you leave. The counter shows how many stones remain, including the sun.

| Key | Action |
| --- | --- |
| Space or Enter | Begin, advance to the next garden or replay after the ninth |
| WASD or arrow keys | Hop to an adjacent stone. Tap once per hop. |
| Z | Undo a hop |
| H | Highlight a safe move or show how far to rewind |
| R | Restart the current garden |

Select **Orchard** in the editor and set the script property **StartGarden** from 1 to 9 to choose the first board. Each string in the `gardens` table in `Scripts/Garden.lua` lays out one playable path. For a new layout, trace a path with WASD without crossing the same stone twice. Hints follow that authored path.

Pip, the pond, the koi, the stepping stones and the bell sounds are original Strata assets. The source project includes their geometry and audio recipes in `Games/BuildArcade.py`.
