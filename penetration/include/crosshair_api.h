#pragma once

#if defined(_WIN32)
#  if defined(CROSSHAIR_BUILD)
#    define CROSSHAIR_API extern "C" __declspec(dllexport)
#  else
#    define CROSSHAIR_API extern "C" __declspec(dllimport)
#  endif
#  define CROSSHAIR_CALL __cdecl
#else
#  define CROSSHAIR_API extern "C" __attribute__((visibility("default")))
#  define CROSSHAIR_CALL
#endif

// API v35: first-surface material checks use pristine weapon damage and ignore
// range-only updates, so distance falloff before the surface cannot flip the
// penetration color. Resolver owns a temporary module reference; shutdown
// joins the worker and releases that reference after its thread has exited.
// Probe result -3 means resolver is pending or shutdown has started.
CROSSHAIR_API unsigned int CROSSHAIR_CALL crosshair_api_version(void) noexcept;
CROSSHAIR_API int CROSSHAIR_CALL crosshair_self_test(void) noexcept;
CROSSHAIR_API int CROSSHAIR_CALL crosshair_weapon_supported(int weapon_item_id) noexcept;
CROSSHAIR_API int CROSSHAIR_CALL crosshair_probe_first_surface(
    const float* eye,
    const float* forward,
    int weapon_item_id,
    float probe_distance,
    float weapon_range) noexcept;
CROSSHAIR_API void CROSSHAIR_CALL crosshair_shutdown(void) noexcept;
