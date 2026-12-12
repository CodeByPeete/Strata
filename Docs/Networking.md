# Two-player LAN sessions

StrataPlayer and exported Game executables support one guest on a trusted local network. The host runs the game and reserves the arrow keys for the guest. Both machines render the host's scene and play effects from their own game files.

## Play Driftglass

Use the same build, game and `--seed` on both machines. For a test with two windows on one machine, run these in separate terminals from the repository root.

```sh
./build/bin/StrataPlayer --project Games/Driftglass --host 127.0.0.1:24680
./build/bin/StrataPlayer --project Games/Driftglass --join 127.0.0.1:24680
```

For two machines, replace `127.0.0.1` in both commands with the host's local IPv4 address. With an exported game run `./Game --host IP:PORT` or `./Game --join IP:PORT`. Keep the machine firewall restricted to the intended peers. Sessions use UDP and have no identity verification, encryption, discovery, matchmaking or Internet relay. Keep them on trusted networks.

The host sees **LAN host connected** in the window title. Press **Space** on the host to serve, use **WASD** for Tide and the guest's **arrow keys** for Flare. The host can pause with **P** and restart with **R**. Closing the guest clears remote input. The host keeps running, returns to local or CPU control and can accept another guest. Closing the host ends the guest session.

## Runtime contract

- Both sides load their own project and run local `on_create` hooks to establish the same roster. Protocol 2 fingerprints the canonical startup scene, ordered animation clip names per model and protocol version. This 32-bit compatibility check does not cover asset or script bytes. Keep startup deterministic.
- Only the host steps Lua, physics and gameplay at 60 Hz. `input.connected()` is true on the host while the guest owns the arrows. Local host input continues to control other keys. Guest input consists of four held bits and four press-edge bits sent reliably on change and refreshed every 250 ms.
- ENet sends sequenced visual snapshots at up to 30 Hz, subject to the host frame rate. Each is a delta from the startup scene. Losing one leaves the next usable. The guest validates each candidate before publication and displays it directly. There is no client prediction or interpolation.
- A separate reliable channel carries the final play or stop command per voice per frame. A guest resolves IDs against pre-existing local audio components. It never loads an asset or executes a script supplied in a packet.
- Keep the entity set, parent links, cameras, mesh sources and audio components fixed after startup. Pool objects and toggle visibility. Scripts, rigid-body state, environment settings and files stay local.
- Limit games to 4,096 entities and 128 KiB per snapshot. Replicated vector components, light intensity, light range and animation speed have a maximum magnitude of 1,000,000. Minimized windows may stop servicing events, and an inactive session can time out after five seconds.
- Networking requires an explicit `--host` or `--join` in a windowed runtime. Offline play and CLI replay open no listening socket. Use a numeric unicast IPv4 address with a port from 1 to 65535.

## Visual snapshots

| Group | Host data |
| --- | --- |
| Transform | Local position, rotation and scale. The guest reconstructs world poses using the shared hierarchy. |
| Mesh | Visibility, tint, emission, metallic and roughness factors. |
| Animation | Clip index, double-precision clock in seconds, signed playback speed and loop flag. |
| Light | Add, remove or change directional, point and spot lights, including color, intensity, direction, range and cone angles. |
| Camera | Target, field of view, minimum aspect and primary flag. |
| HUD | The current frame's drawing commands and text. |

Each peer imports each distinct mesh source once during LAN setup to index up to 65,535 local clips. The 15-byte animation record references this catalog by a 16-bit index. Zero selects the rest pose. Guests sample their own rigs at the transmitted times, including reverse playback and non-looping clips. No bone matrices travel over the network. A lost snapshot can delay the visible pose until the next update.

Run `ctest --test-dir build -C Release -R '^Network\.' --output-on-failure` for protocol, malformed packet, mismatch, disconnect, input, Skywatch and Driftglass loopback tests. The tests bind an ephemeral loopback port and need no physical audio device, display or GPU. For a local timing sample, run `ctest --test-dir build -C Release -R '^Network\.Skywatch$' -V`. It reports delivered updates, combined host and guest time over 240 simulated ticks and the final visual payload size before transport headers.
