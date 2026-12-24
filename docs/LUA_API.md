# LuaJIT API — `penetration.dll` API 35

This document describes the native exports used by `lua/crosshair.lua`. The DLL and Lua script run inside the same Windows x64 process.

## FFI declarations

```lua
ffi.cdef[[
    unsigned int __cdecl crosshair_api_version(void);
    int __cdecl crosshair_self_test(void);
    int __cdecl crosshair_weapon_supported(int weapon_item_id);
    int __cdecl crosshair_probe_first_surface(
        const float* eye,
        const float* forward,
        int weapon_item_id,
        float probe_distance,
        float weapon_range
    );
    void __cdecl crosshair_shutdown(void);
]]
```

The canonical Lua implementation in `lua/crosshair.lua` also declares the required WinAPI functions to resolve `%LOCALAPPDATA%` and loads exactly:

```text
%LOCALAPPDATA%\skeet\native\penetration.dll
```

It rejects a DLL whose `crosshair_api_version()` is not `35`, and it requires `crosshair_self_test()` to return `1` before activating the native probe.

## Export reference

| Export | Return | Purpose |
|---|---|---|
| `crosshair_api_version()` | `unsigned int` | Returns API version `35` and queues asynchronous native signature resolution. |
| `crosshair_self_test()` | `int` | Checks built-in weapon-profile, vector and native-layout invariants; `1` means pass. |
| `crosshair_weapon_supported(item_id)` | `int` | Returns `1` for an item ID in the compiled weapon table, otherwise `0`; a supported item also requests resolver work. |
| `crosshair_probe_first_surface(...)` | `int` | Traces the world along the supplied aim ray and classifies the first surface before the cutoff. |
| `crosshair_shutdown()` | `void` | Prevents further active native calls, waits for in-flight calls and joins the resolver worker before releasing its temporary module reference. |

## Probe parameters

- `eye`: pointer to three floats containing the ray start in world coordinates.
- `forward`: pointer to three floats containing the ray direction. The native implementation normalizes it.
- `weapon_item_id`: current weapon item definition ID; it must exist in the compiled table.
- `probe_distance`: maximum distance at which a surface may affect the result. The Lua integration passes the nearest target-candidate distance when a candidate exists, otherwise the weapon range.
- `weapon_range`: current weapon range from the Lua combat context; the native trace uses the full range so trace update distances and weapon stats use the same scale.

The DLL performs a world-only trace; the native penetration decision does not require an enemy entity behind the surface. The Lua hitbox-candidate scan is used separately for the `On enemy` state and for the surface cutoff.

## Probe result codes

| Result | Meaning | Lua behavior |
|---:|---|---|
| `1` | First actual surface update within the cutoff is penetrable using the weapon's compiled profile and the engine penetration handler. | `Penetration Color` |
| `2` | First actual surface update within the cutoff blocks the weapon. | Normal crosshair color |
| `0` | No actual surface update was found before the cutoff. | `On enemy` only if Lua also has a target candidate; otherwise normal color |
| `-1` | Invalid input, incompatible client image/layout, invalid trace data or guarded C++/SEH failure. | Normal color |
| `-2` | Unsupported weapon item ID. | Normal color |
| `-3` | Resolver is not ready, or shutdown has started. | Normal color; a later probe may succeed once resolver setup completes |

Range-only trace updates are not interpreted as material contacts. For the first actual surface update, the native code creates fresh `BulletStats` from the weapon profile and invokes the engine penetration handler once. The result is a penetrability classification, not a calculation of exact damage at the crosshair position.

## Initialization and asynchronous resolver

The first `crosshair_api_version()` call queues signature resolution on a worker thread instead of scanning the client image inside the Lua/game callback. The resolver checks the loaded `client.dll` image against the timestamp compiled into the current source. A mismatched client build is not treated as compatible.

While the worker is pending, `crosshair_probe_first_surface()` returns `-3`. Do not interpret that as a blocked surface.

## Shutdown order

The Lua script uses this order in its `shutdown` event:

1. Call `crosshair_shutdown()` while the `ffi.load` namespace is still referenced.
2. The native lifecycle guard prevents new active calls, waits for current calls to finish, signals/joins the resolver worker, and releases its temporary module reference only after the worker exits.
3. Clear Lua references to scratch buffers, the DLL namespace and the FFI module.
4. Run two garbage-collection passes so the LuaJIT FFI loader can release its own reference.

Do not call `FreeLibrary` manually from Lua. The source does not permanently PIN this DLL. The project documents the intended native/FFI lifetime sequence, but actual file-unlock and in-game stop/reload behavior must still be verified in the target CS2/Lua runtime.

## Weapon profiles and build coupling

The source contains 34 weapon profiles. Damage, penetration and range-modifier values are attributed in the source comments to `weapons.vdata` build `1.42.0.1` dated 2026-12-07. The client-side trace ABI and signature patterns are also tied to the supplied game image. Revalidate the project after CS2 updates; do not assume these values or structures are stable public APIs.
