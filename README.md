# Penetration for CS2 — `penetration.dll`

Windows x64 native library and LuaJIT Crosshair integration for checking whether the **first world surface** along the aim ray can be penetrated by the current weapon. The native API version is **35**. The Lua script version string remains **1.3.3.7**.

This repository is the standalone native/Lua project. It does not contain a prebuilt DLL.

## How it works

- Lua reads the local eye position and aim direction, then finds the nearest geometric enemy hitbox candidate.
- Lua passes the ray, current weapon item ID, weapon range and candidate distance cutoff to `penetration.dll`.
- The DLL performs a world-only trace across the weapon range. Range-only trace updates are ignored for material classification.
- At the first actual surface update within the cutoff, the native code calls the engine penetration handler once using a fresh `BulletStats` initialized from the current weapon profile.
- Surfaces behind an already visible target are outside the cutoff and cannot change the penetration result.

The native penetration decision is based on the world surface and weapon profile, not on the presence of an enemy behind the wall. Lua's target candidate scan is used for the separate **On enemy** color and to establish the distance cutoff.

## Result codes

`crosshair_probe_first_surface()` returns:

| Result | Meaning |
|---:|---|
| `1` | The first actual world surface within the cutoff is penetrable for the supplied weapon profile. |
| `2` | The first actual world surface within the cutoff blocks the weapon. |
| `0` | No actual surface update was found before the cutoff (for example, a clear path to the candidate). |
| `-1` | Invalid input, incompatible client image/layout, invalid trace data or guarded native failure. |
| `-2` | Weapon item ID is not in the supported weapon-profile table. |
| `-3` | Native signature resolver is pending/not ready, or shutdown has started. |

The Lua script maps `1` to Penetration Color, `0` with a target candidate to On enemy, and all other results to the normal crosshair state.

## What this project does not do

- It does not calculate exact damage at an arbitrary point on the map
- It does not scan every wall in the camera frustum
- It does not change world geometry or material alpha

## Compatibility

- Windows x64 only; CMake requires 3.25 or newer
- Lua host must provide the RazeClub/Skeet APIs used by `lua/crosshair.lua`, including LuaJIT FFI and the `api.protect` wrapper
- Expected native API: `35`
- The Lua source reports version `1.3.3.7`
- The C++ resolver checks the PE timestamp of the loaded `client.dll` against `0x6B208D87` (the supplied client image timestamp recorded in the source as 2026-12-15 00:44:55 UTC). A different client build is not confirmed compatible
- The 34 weapon profiles are sourced in the C++ file from `weapons.vdata` build `1.42.0.1` dated 2026-12-07. They may require revision after a game data update

## Repository layout

```text
penetration-cs2-main/
├── penetration/
│   ├── CMakeLists.txt
│   ├── CMakePresets.json
│   ├── include/crosshair_api.h
│   ├── src/crosshair.cpp
│   ├── tests/crosshair_tests.cpp
│   ├── stubs/                 # Minimal stubs for Clang syntax-only checks
├── README.md
├── README_RU.md
├── crosshair.lua
└── docs/
    ├── LUA_API.md
    └── VERIFICATION_RU.md
```

## Build

Use a Visual Studio Developer Command Prompt with the x64 environment and CMake 3.25+:

```bat
cmake --preset vs2026-x64
cmake --build --preset vs2026-release --clean-first --parallel
ctest --preset vs2026-release --output-on-failure
```

The expected output files are:

```text
build\vs2026-x64\bin\Release\penetration.dll
build\vs2026-x64\bin\Release\crosshair_tests.exe
```

The target is internally named `crosshair_penetration`; its output filename is `penetration.dll` to match the Lua loader path `crosshair_tests` checks the exported API version, built-in invariants, known weapon profiles, input validation and repeated shutdown. It does not connect to CS2 and cannot validate the live engine ABI or real surface behavior

## Installation

1. Stop the standalone Crosshair Lua script
2. Copy the built `penetration.dll` to `%LOCALAPPDATA%\skeet\native\penetration.dll`
3. Copy `lua/crosshair.lua` to the Lua scripts directory used by the host
4. Load the script and enable its `Crosshair` control. Disable any duplicate Crosshair renderer in another script

The Lua script loads only the canonical `%LOCALAPPDATA%/skeet/native/penetration.dll` path and rejects an API version other than 35

## Shutdown and module lifetime

`crosshair_shutdown()` stops new native work, waits for in-flight exported calls, joins the signature-resolver worker and releases the worker's temporary module reference. The Lua shutdown callback then clears its FFI references and requests two garbage-collection passes. There is no permanent module PIN in this version. Runtime unloading/file-unlock behavior inside the target Lua host and CS2 process remains an in-game validation item; it is not claimed as verified by the static checks

The native source contains no file logger, trace log output or diagnostic-stage export. The API surface is limited to the functional exports declared in `include/crosshair_api.h`

## Documentation

- [`docs/LUA_API.md`](docs/LUA_API.md) — FFI signatures, result codes and shutdown order
- [`docs/VERIFICATION_RU.md`](docs/VERIFICATION_RU.md) — what was checked and what remains unverified
