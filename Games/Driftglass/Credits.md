# Driftglass

Play air hockey above the old port. Guide the amber puck into the opposite illuminated gate. Contact near the rim of your striker redirects the puck. Longer rallies pick up speed. The first side to light all five score marks wins.

- **Space** serves. Hold **W** or **S** on the first serve for a shallower angle.
- **WASD** moves Tide on the left. The right striker starts under computer control.
- **Tab** starts a fresh local match against another player on the **arrow keys**. Press Tab again to return to solo.
- **P** freezes the match. **R** resets scores and returns to the serve screen.
- For two machines on a trusted LAN use the same exported build. Start the host with `./Game --host IP:PORT` and the guest with `./Game --join IP:PORT`. Substitute the host's local IPv4 address and UDP port on both machines. The guest controls Flare with the arrows. The host serves, pauses and resets. The game has no built-in authentication or encryption.

Select **Match** in StrataEditor to tune FirstTo (1–9), ComputerSpeed (1–10) and LocalDuel in Script properties. Play uses an isolated scene copy. The amber point light follows the puck through its parent transform, including on the LAN guest.

The Strata project created the original rink, city, strikers and synthesized sound effects. Source geometry and synthesis are in `Tools/BuildDriftglass.py`.
