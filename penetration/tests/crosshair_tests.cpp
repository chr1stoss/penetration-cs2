#include "crosshair_api.h"

#include <cmath>
#include <iostream>

int main() {
    if (crosshair_api_version() != 35U) {
        std::cerr << "unexpected API version (expected 35)\n";
        return 1;
    }
    if (crosshair_self_test() != 1) {
        std::cerr << "native self-test failed\n";
        return 2;
    }
    if (crosshair_weapon_supported(9) != 1 || crosshair_weapon_supported(7) != 1
        || crosshair_weapon_supported(40) != 1 || crosshair_weapon_supported(4) != 1) {
        std::cerr << "known weapon profile missing\n";
        return 3;
    }
    if (crosshair_weapon_supported(31) != 0) {
        std::cerr << "Zeus must not be a bullet weapon\n";
        return 4;
    }
    const float eye[3] = {0.0F, 0.0F, 64.0F};
    const float forward[3] = {1.0F, 0.0F, 0.0F};
    if (crosshair_probe_first_surface(nullptr, forward, 9, 100.0F, 8192.0F) != -1) {
        std::cerr << "invalid input validation failed\n";
        return 5;
    }
    if (crosshair_probe_first_surface(eye, forward, 9, 8192.1F, 8192.0F) != -1) {
        std::cerr << "probe distance may not exceed weapon range\n";
        return 7;
    }
    if (crosshair_probe_first_surface(eye, forward, 31, 100.0F, 8192.0F) != -2) {
        std::cerr << "unsupported weapon validation failed\n";
        return 6;
    }
    crosshair_shutdown();
    if (crosshair_weapon_supported(9) != 0) {
        std::cerr << "exports must reject calls after shutdown\n";
        return 8;
    }
    crosshair_shutdown();
    return 0;
}
