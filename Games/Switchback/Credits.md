# Switchback

Carry power across the sky factory. Land beside the three orange relays in order. A cyan relay saves a checkpoint. Falling costs one of three charges. Reach the final relay with all nine gears for a perfect shift.

| Key | Action |
| --- | --- |
| Enter | Begin or play again |
| A / D or left / right | Move |
| Space, W or up | Jump. Hold for more height or release early for a shorter hop. |
| R | Restart the entire shift |

The mint pad launches you automatically. Keep moving right through the jump. If you skip an orange relay, return to activate it before moving on.

The **Motor** entity controls a rotation-locked physics box. Test the **Speed** property between 4.68 and 6 m/s. Three downward rays test footing, including the edges of platforms. Jump presses remain buffered for eight ticks and a short grace period permits takeoff just beyond an edge. Collectibles and relays use triggers. The first three platforms are in the scene. The rest are defined in the `course` table in `Scripts/Switchback.lua`.

The courier, foundry, brass machinery and synthesized sounds are original Strata assets. The source project includes their geometry and audio recipes in `Games/BuildArcade.py`.
