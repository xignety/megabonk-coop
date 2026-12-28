# Megabonk Co-op Mod (4-Player Native Peer-to-Peer)

A **zero-mod-loader, zero-dedicated-server**, native C++20 Peer-to-Peer co-op mod for **Megabonk** (Unity IL2CPP x64).  
Players install the mod by dropping a single **`version.dll`** file directly into the Megabonk game folder—no BepInEx, MelonLoader, mod manager, or external server required.

## Features

- **True Single-File Drop-In (`version.dll`)**: Proxies all 17 Windows `version.dll` exports transparently to `System32\version.dll`, then hooks `GameAssembly.dll` (Unity IL2CPP v29) dynamically at runtime via MinHook.
- **100% Built-In Peer-to-Peer Lobby & Direct Connection System (Up to 4 Players)**:
  - **Embedded P2P Host**: Hosting runs directly inside the host player's game—no separate server executable to run.
  - **Self-Contained P2P Invite Codes (`MB-XXXXX-XXXXX-XXXXX`)**: Automatically discovers your public IP (via RFC 5389 STUN) and local LAN IP, attempts **Automatic UPnP Router Port Forwarding**, and generates copyable invite codes with built-in CRC8 typo checking and private lobby PINs.
  - **Built-In P2P Lobby Browser**: Automatically discovers open co-op lobbies on your LAN or virtual LAN (ZeroTier, Tailscale, Radmin VPN, Hamachi) via UDP broadcast with 1-click Join.
  - **Direct IP:Port Connection**: Connect directly to any friend's `IP:Port` at any time.
  - **Synchronized Map Seeds**: Syncs `MapGenerationController.mapSeed` across all 4 friends so everyone spawns on the exact same map.
- **Friend Map & Radar**:
  - Always-on **Squad Radar Minimap** (top-right) showing friends' real-time positions, facing cones, off-edge distance arrows, Boss marker, and pulsing pings.
  - **Tactical Full World Map (`M`)**: Shows the whole squad, character classes, levels, distances, and lets you **left-click anywhere to drop a 12-second map ping** visible to all friends.
  - Optional **3D World Teammate Markers** + native Megabonk `MinimapCamera` directional arrows.
- **Native In-Game Voice Chat**:
  - Built directly on Windows **WASAPI** (zero external audio dependencies) with a low-latency **16 kHz IMA-ADPCM 4:1** codec (~65 kbps) streamed Peer-to-Peer over UDP.
  - Supports **Push-to-Talk** (configurable key, default `V`), **Voice Activity Detection (Open Mic)** with sensitivity slider, live mic level meter, self-mute, master volume, and per-friend volume & mute controls.
- **Configurable Gameplay Toggles (Host-Synced)**:
  - **Shared XP**: Intercepts `PlayerInventory.AddXp` and grants teammates XP automatically.
  - **Shared Items**: Intercepts `ItemInventory.AddItem` and grants teammates the exact `EItem` pickup.
  - **Co-op Challenges**: 8 built-in team challenges (individually toggleable by the host) with live HUD progress bars and completion popups:
    1. *Squad Slaughter* — Eliminate 250 enemies together
    2. *Horde Breakers* — Eliminate 1,000 enemies together
    3. *Boss Busters* — Defeat a Stage Boss together
    4. *Pack Tactics* — Stay within 25m of a friend for 120 seconds
    5. *Untouchable Squad* — Survive 5 minutes with 0 squad deaths
    6. *Loot Goblin Pact* — Share 15 items across the squad
    7. *Power Surge* — Reach Level 20 on every active squad member
    8. *Marathon Bonkers* — Survive 10 minutes together in one run

---

## How to Install (No Mod Loader Needed)

1. Build or download **`version.dll`** (see *Building* below).
2. Copy **`version.dll`** directly into your Megabonk game folder next to `Megabonk.exe`:
   ```text
   C:\Program Files (x86)\Steam\steamapps\common\Megabonk\version.dll
   ```
3. Launch **Megabonk** normally through Steam.
4. Press **`F1`** (or **`Insert`**) in-game to open the Co-op Menu, and **`M`** to open the Tactical World Map.

> **Uninstall:** Delete `version.dll` (and optionally `megabonk_coop.ini` / `megabonk_coop.log`) from your Megabonk folder.

---

## Playing Peer-to-Peer With Friends

1. **Host:** Press `F1` → **P2P Lobbies & Direct** → enter a Lobby Name and click **Host P2P Lobby**.
   - The mod automatically attempts **UPnP port forwarding** on UDP port `27770` and generates an **Internet P2P Code** and a **LAN/VPN P2P Code** (`MB-XXXXX-XXXXX-XXXXX`).
   - If your lobby is marked **Public**, friends on the same LAN or virtual LAN (ZeroTier / Tailscale / Radmin) will also see it automatically in their **Built-In P2P Lobby Browser**.
2. **Friends Joining:** Press `F1` and choose any of the 3 ways:
   - Paste the host's **P2P Invite Code** and click **Join P2P Code**
   - Click **Refresh** in the **Built-In P2P Lobby Browser** and click **Join**
   - Enter the host's **IP & Port** and click **Connect Direct**

---

## In-Game Controls

| Key | Action |
|---|---|
| `F1` or `Insert` | Toggle Co-op Menu (P2P Lobbies, Direct IP, Toggles, Challenges, Voice, Chat) |
| `M` | Toggle Full Tactical Friend Map (left-click on map to Ping) |
| `V` *(default)* | Push-to-Talk voice chat (configurable in Voice Chat tab) |
| `Esc` | Close open Co-op Menu or Full Map |

---

## Building `version.dll`

### Option 1: Build Locally (Visual Studio 2022 + Desktop Development with C++)
```powershell
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
# Output: build\Release\version.dll
```
*(Compiled with `/MT` static runtime so friends do not need any Visual C++ Redistributable installed.)*

### Option 2: Automatic Cloud Build (GitHub Actions)
1. Push this folder to a GitHub repository.
2. Open the **Actions** tab → run **Build Megabonk Co-op Mod (version.dll)**.
3. Download **`MegabonkCoop-DropIn-x64`** from the workflow run's Artifacts.

---

## Architecture Overview

| Component | Path | Purpose |
|---|---|---|
| Proxy Loader | `mod/version.def`, `mod/src/proxy/version_proxy.cpp` | Transparently forwards all 17 Windows `version.dll` APIs |
| IL2CPP Resolver | `mod/src/game/il2cpp_api.cpp` | Dynamically binds Unity IL2CPP v29 classes/methods/fields from `GameAssembly.dll` |
| Game Hooks | `mod/src/game/megabonk_hooks.cpp` | Hooks `MyPlayer`, `PlayerInventory`, `ItemInventory`, `MapGenerationController`, `Enemy`, `PlayerHealth`, `GameManager`, `MinimapCamera` |
| Co-op Challenges | `mod/src/game/coop_challenges.cpp` | Tracks and syncs 8 configurable team challenges |
| P2P Discovery & NAT | `mod/src/net/p2p_discovery.cpp` | Base32+CRC8 P2P Invite Codes, STUN public IP discovery, automatic UPnP IGD port forwarding |
| P2P Networking | `mod/src/net/protocol.h`, `mod/src/net/net_manager.cpp` | Embedded 4-player P2P Host/Client, Direct IP:Port, LAN/VPN Lobby Browser |
| Native Voice Chat | `mod/src/voice/voice_codec.h`, `mod/src/voice/voice_chat.cpp` | WASAPI capture/playback + 16 kHz IMA-ADPCM codec |
| DX11 Overlay & Map | `mod/src/ui/dx11_hook.cpp`, `mod/src/ui/coop_ui.cpp` | Dear ImGui DX11 overlay, Squad Radar, Full Map, Party HUD |
| Native Unit Tests | `tests/p2p_unit_tests.cpp` | Tests P2P Invite Code round-trip/CRC8, ADPCM voice codec, and Co-op Challenges |
