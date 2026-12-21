# IronField

A third-person Action-RTS prototype built in **Unreal Engine 5.9 (C++)**. Fight directly as a melee hero with directional blocking and combos, then switch into an overhead tactical mode to command squads, arrange formations, and build modular castles to control territories across the map.

## Core Systems

| System | Key Classes | What It Does |
| :--- | :--- | :--- |
| **Melee Combat & Vitals** | `UIFCombatComponent`, `UIFPlayerCombatComponent`, `UIFHealthComponent`, `UIFStaminaComponent` | Data-driven 3-hit combo buffering, directional shield blocking, guard attacks, guard-break stuns, and a leap slam ability. Uses multi-sample socket blade sweeps, async-loaded montages/VFX, event-driven health, and active-only stamina ticking. |
| **Tactical Command & Formations** | `UIFTacticalCommandComponent`, `AIFTacticalCameraRig`, `FIFFormationSolver` | `Tab` slows the world to `0.35x` and hands control to an un-dilated overhead RTS camera. Supports click/marquee squad selection, Move/Attack/Follow orders, and NavMesh-clipped `Line`, `Square`, and `Circle` formations assigned via the Hungarian algorithm. |
| **Modular Castle Building** | `UIFBuildingComponent`, `FIFBuildingSnapSolver`, `AIFStructure`, `AIFGateDoor` | Snap-to-grid placement for walls, corners, gates, hinged gate doors, stairs, wooden walkways, corner walkways, and guard towers. Validates territory ownership, slope, pawn overlap, and 3D OBB collisions while carving dynamic RecastNavMesh. |
| **Territories & Match Flow** | `AIFTerritory`, `AIFGameMode`, `AIFGameState` | Maps are divided into Dawn, Neutral, and Dusk territories. Capturing a flag transfers surviving structures intact; destroying a Keep collapses that territory's fortifications. Matches end when one faction loses all territories or the hero dies with no friendly Keep left to respawn at. |
| **Soldier AI & Crowd** | `AIFUnitAIController`, `UIFCrowdSubsystem` | Behavior Trees with sight perception, target memory, and leashed self-defense. Uses team collision channels (`PawnTeamA` / `PawnTeamB`) plus a central crowd subsystem for spatial-hashed separation, hero parting, `MOVE_NavWalking` projection, and cached attacker-ring sorting. |
| **Animation & UI** | `UIFBaseAnimInstance`, `UIFPlayerAnimInstance`, `UIFTacticalHUDWidget` | Multi-threaded native `AnimInstance` updates (`NativeThreadSafeUpdateAnimation`) with zero per-frame Blueprint VM overhead, paired with event-driven UMG widgets cached via `InvalidationBox`. |

## Controls

| Mode | Input | Action |
| :--- | :--- | :--- |
| **Action** | `W / A / S / D`, `Space`, `Left Shift` | Move, jump, sprint |
| **Action** | `LMB` / `RMB (Hold)` / `Q` | 3-hit combo (or guard attack) / directional block / leap slam |
| **Action** | `E` | Interact with nearby structures (toggle gate doors) |
| **Both** | `Tab` / `P` | Toggle Tactical Command mode / Pause |
| **Tactical** | `W / A / S / D`, `Q / E`, `Scroll` | Pan, rotate yaw, and zoom camera |
| **Tactical** | `LMB` (`Shift + LMB`) | Select soldiers (click or marquee), select structure, or confirm build |
| **Tactical** | `RMB` (click or drag) | Move with formation preview, attack target, follow hero, or cancel build |
| **Tactical** | `1 / 2 / 3` · `R` | Switch `Line` / `Square` / `Circle` formation · Rotate structure preview |

## Repository Structure

```text
IronField/
├── Config/                  # Engine, input, game, and editor configuration (.ini)
├── Source/IronField/        # C++ gameplay modules (Public/ & Private/)
│   ├── AI/                  # Behavior Tree tasks, squad AI, crowd subsystem
│   ├── Animation/           # Thread-safe native AnimInstances
│   ├── Castle/              # Modular snap solver, structures, gate doors
│   ├── Character/           # Hero & unit characters
│   ├── Combat/              # Combos, directional blocking, blade sweeps, projectiles
│   ├── Core/                # GameMode, GameState, territories, match flow
│   ├── Economy/             # Resource economy & supply logic
│   ├── Environment/         # Lighting/world helpers
│   ├── Stats/               # Health & stamina components
│   ├── Tactical/            # RTS camera rig, formations, command component
│   └── UI/                  # C++ widget bases & HUD data bindings
└── Content/IronField/       # Project assets (Blueprints, DataAssets, UMG, maps)
    ├── AI/                  # Behavior Trees, Blackboards, commander DataAssets
    ├── Characters/          # Hero/unit Blueprints, animations, faction materials
    ├── Combat/              # Combat DataAssets & montage/VFX configs
    ├── Core/                # GameMode/GameState Blueprints & faction registry
    ├── Economy/             # Economy DataAssets
    ├── Environment/         # Landscape/environment assets
    ├── Input/               # Enhanced Input actions & mapping contexts
    ├── Maps/                # FortressShowcase, MainLevel, StressTestLevel
    ├── Materials/           # Shared master materials
    ├── Structures/          # Modular structure Blueprints, meshes, materials, textures
    ├── Tactical/            # Tactical camera/selection assets
    ├── UI/                  # Designer-authored WBP_* layouts & style DataAssets
    └── VFX/                 # Niagara systems & decals
```

## Tech & Repo Notes

- **Engine & Toolchain:** Unreal Engine 5.9 on Windows, Visual Studio 2022 (MSVC).
- **C++ vs. Blueprints:** All gameplay systems live in `Source/IronField/`. Blueprints are used strictly for meshes, data assets, animation graphs, and UMG layouts—no EventGraph gameplay logic.
- **Excluded Third-Party Assets:** External Fab/Marketplace packs (`Content/Paragon*/`, `Content/MedievalAssets/`, `Content/Megaplant_Library/`, `Content/ThirdParty/`) and local Chaos Geometry Collections (`Content/IronField/Structures/Destruction/GC_*.uasset`) are gitignored, along with raw DCC source files (`*.blend`, `*.blend1`, `*.fbx`, `*.obj`, `*.psd`, `*.spp`, `*.exr`, `*.hdr`). All C++ source, configs, data assets, and UI assets are tracked and compile cleanly in UE 5.9.
