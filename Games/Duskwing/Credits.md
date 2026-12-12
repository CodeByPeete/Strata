# Duskwing

Fly the Kite through 24 gold gates before sunset. The lower-right instrument shows the next gate relative to the ship. Move the white dot inside the ring until the ring turns cyan. Score 100 per gate, 75 extra for a bullseye and 10 per consecutive prior hit up to a 100-point streak bonus. Three misses end a flight. A perfect run earns 6,050 points.

| Key | Action |
| --- | --- |
| Space or Enter | Launch or fly again |
| C on the title or results screen | Switch between Race and slower Cruise mode |
| A / D or left / right | Bank |
| W / S or up / down | Climb or dive |
| P | Pause or resume |
| R | Retry immediately |

Set **Cruise** on the **Kite** script to start at 65% speed. The three sectors in `Scripts/Flight.lua` specify gate centers as horizontal and vertical coordinates in meters. Collision checks use the ship center at each gate crossing. Coast sections and hoops wrap behind the camera so the number of active objects stays constant.

The Kite, canyon, sunset, gate geometry and synthesized sounds are original Strata assets. The source project includes their geometry and audio recipes in `Games/BuildArcade.py`.
