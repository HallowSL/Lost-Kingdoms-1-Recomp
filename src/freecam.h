// The free camera (host_ui.h), put in place of the game's as the game builds its view. Both
// games keep the eye, then pitch, yaw and roll, in the same way at different offsets.
#pragma once
#include "recomp.h"
#include "host_ui.h"

// Called where the view is built, on the guest thread. True while the free camera is in
// place. The game's own camera is kept as it was and put back at the end: with the world held
// still nothing else would.
static inline bool free_camera(uint32_t cam, int eye, int pitch) {
    static bool was;
    static uint32_t keep[6];
    const uint32_t at[6] = {cam + eye, cam + eye + 4, cam + eye + 8, cam + pitch, cam + pitch + 4, cam + pitch + 8};
    if (!host_ui::free_on()) {
        if (was) for (int i = 0; i < 6; i++) ST32(at[i], keep[i]);
        was = false;
        return false;
    }
    if (!was) {
        for (int i = 0; i < 6; i++) keep[i] = LD32(at[i]);
        const float e[3] = {(float)LDF32(at[0]), (float)LDF32(at[1]), (float)LDF32(at[2])};
        host_ui::free_begin(e, (float)LDF32(at[3]), (float)LDF32(at[4]));
        was = true;
    }
    float e[3], p, y;
    host_ui::free_view(e, &p, &y);
    for (int i = 0; i < 3; i++) STF32(at[i], e[i]);
    STF32(at[3], p); STF32(at[4], y); STF32(at[5], 0.0f);
    return true;
}
