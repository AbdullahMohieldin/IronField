# IronField

A third-person Action-RTS prototype built in **Unreal Engine 5.9 (C++)**. Fight directly as a melee hero with directional blocking and combos, then switch into an overhead tactical mode to command squads, arrange formations, build modular walkable castles, and deploy field-built siege engines across contested territories.

## Core Systems

| System | Key Classes | What It Does |
| :--- | :--- | :--- |
| **Melee Combat & Vitals** | `UIFCombatComponent`, `UIFPlayerCombatComponent`, `UIFHealthComponent`, `UIFStaminaComponent` | Data-driven 3-hit combo buffering, directional shield blocking, guard attacks, guard-break stuns, and a leap slam ability. Uses multi-sample socket blade sweeps, async-loaded montages/VFX, event-driven health, and active-only stamina ticking. |
| **Tactical Command & Formations** | `UIFTacticalCommandComponent`, `AIFTacticalCameraRig`, `FIFFormationSolver` | `Tab` slows the world to `0.35x` and hands control to an un-dilated overhead RTS camera. Supports click/marquee squad and siege selection, Move/Attack/Follow/Crew orders, enemy wall-deck assault targeting, and NavMesh-clipped `Line`, `Square`, and `Circle` formations assigned via the Hungarian algorithm. |
| **Modular Walkable Castles** | `UIFBuildingComponent`, `FIFBuildingSnapSolver`, `AIFStructure`, `AIFGateDoor`, `AIFGuardTower` | Connector-driven placement for integral wide battlements (`WallSegment`, `WallCorner`, `Gatehouse` + dual hinged `GateDoorLeaf`, `WallStairs`, `GuardTower`, `Keep`, `Barracks`, `GoldMine`, `PowerExtractor`, `Farm`). Keeps require owned territory while other structures and siege sites can be built on open ground outside hostile buffers, with dynamic RecastNavMesh updates and Chaos fracture destruction. |
| **Field-Built Siege Engines** | `AIFSiegeEngine`, `AIFBatteringRam`, `AIFSiegeTower`, `UIFSiegeCrewComponent` | Lightweight `APawn` siege machines built in the field by workers, pushed by melee-only crews, and recolored at runtime from `UIFFactionRegistryDataAsset`. Battering Rams breach gates and walls with front-arc ranged protection; Siege Towers dock flush onto enemy battlements (`Z = 450 cm`), lower an assault bridge, and create a live walkable ramp onto enemy walls. |
| **Economy & Recruitment** | `UIFEconomySubsystem`, `UIFRecruitmentSubsystem`, `AIFEconomyStructure`, `AIFBarracksStructure` | Gold, Power, and Supplies economy driven by `GoldMine`, `PowerExtractor`, and `Farm` structures, worker construction flow (`UnderConstruction`), and squad recruitment with siege-exempt upkeep. |
| **Territories & Match Flow** | `AIFTerritory`, `AIFGameMode`, `AIFGameState`, `UIFFactionRegistryDataAsset` | Supports 3 competing factions (**Dawn**, **Dusk**, **Verdant**) plus Neutral territories. Capturing a flag transfers surviving structures intact; destroying a Keep collapses that territory's fortifications. Matches end when one faction loses all territories or the hero dies with no friendly Keep left to respawn at. |
| **Soldier AI & Crowd** | `AIFUnitAIController`, `AIFCommanderAIController`, `UIFCrowdSubsystem` | Behavior Trees with sight perception, target memory, and leashed self-defense. Uses team collision channels plus a central crowd subsystem for spatial-hashed separation, hero parting, `MOVE_NavWalking` projection, and cached attacker-ring sorting. |
| **Animation & UI** | `UIFBaseAnimInstance`, `UIFPlayerAnimInstance`, `UIFTacticalHUDWidget` | Multi-threaded native `AnimInstance` updates (`NativeThreadSafeUpdateAnimation`) with zero per-frame Blueprint VM overhead, paired with event-driven UMG widgets cached via `InvalidationBox`. |

## Controls

| Mode | Input | Action |
| :--- | :--- | :--- |
| **Action** | `W / A / S / D`, `Space`, `Left Shift` | Move, jump, sprint |
| **Action** | `LMB` / `RMB (Hold)` / `Q` | 3-hit combo (or guard attack) / directional block / leap slam |
| **Action** | `E` | Interact with nearby structures (toggle gate doors) |
| **Both** | `Tab` / `P` | Toggle Tactical Command mode / Pause |
| **Tactical** | `W / A / S / D`, `Q / E`, `Scroll` | Pan, rotate yaw, and zoom camera |
| **Tactical** | `LMB` (`Shift + LMB`) | Select soldiers or siege engines (click or marquee), select structure, or confirm build |
| **Tactical** | `RMB` (click or drag) | Move with formation preview, attack target, assign siege crew, follow hero, or cancel build |
| **Tactical** | `1 / 2 / 3` · `R` | Switch `Line` / `Square` / `Circle` formation · Rotate structure preview |

## Repository Structure

```text
IronField/
├── Config/                  # Engine, input, game, and editor configuration (.ini)
├── Source/IronField/        # C++ gameplay modules (Public/ & Private/)
│   ├── AI/                  # Behavior Tree tasks, squad/commander/siege AI, crowd subsystem
│   ├── Animation/           # Thread-safe native AnimInstances
│   ├── Castle/              # Modular snap solver, structures, gate doors, placement validator
│   ├── Character/           # Hero, commander, unit characters, siege subclasses & crew component
│   ├── Combat/              # Combos, directional blocking, blade sweeps, projectiles
│   ├── Core/                # GameMode, GameState, faction registry, match flow
│   ├── Economy/             # Resource economy, recruitment, and supply logic
│   ├── Environment/         # Terrain zones and world helpers
│   ├── Siege/               # Lightweight APawn AIFSiegeEngine base class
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
    ├── Maps/                # CastleBuildingDemo, FortressShowcase, MainLevel, StressTestLevel
    ├── Materials/           # Shared master materials
    ├── Siege/               # Unified Siege Engine Blueprints & meshes
    ├── Structures/          # Unified modular structure Blueprints, meshes, materials, textures
    ├── Tactical/            # Tactical camera/selection assets
    ├── UI/                  # Designer-authored WBP_* layouts & style DataAssets
    └── VFX/                 # Niagara systems & decals
```

## Tech & Repo Notes

- **Engine & Toolchain:** Unreal Engine 5.9 on Windows, Visual Studio 2022 (MSVC).
- **C++ vs. Blueprints:** All gameplay systems live in `Source/IronField/`. Blueprints are used strictly for meshes, data assets, animation graphs, and UMG layouts, with no EventGraph gameplay logic. Structures and Siege Engines use a single direct-C++ Blueprint per type with runtime faction material swapping via `UIFFactionRegistryDataAsset`.
- **Excluded Third-Party Assets:** External Fab/Marketplace packs (`Content/Paragon*/`, `Content/MedievalAssets/`, `Content/Megaplant_Library/`, `Content/ThirdParty/`) and local Chaos Geometry Collections (`Content/IronField/Structures/Destruction/GC_*.uasset`) are gitignored, along with raw DCC source files (`*.blend`, `*.blend1`, `*.fbx`, `*.obj`, `*.psd`, `*.spp`, `*.exr`, `*.hdr`). All C++ source, configs, data assets, and UI assets are tracked and compile cleanly in UE 5.9.
