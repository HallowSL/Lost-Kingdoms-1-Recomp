// The games' own culling, made to fit what is on the screen now: 16:9, and a camera the mouse
// takes closer, lower and steeper than the game ever did. Both games ask the same two
// questions of an object, and both get the wrong answer at the edges of such a view.
#pragma once
#include "recomp.h"
#include <cmath>
static inline float cull_f(uint32_t a) { return (float)LDF32(a); }

// Whether a box (x0 x1 y0 y1 z0 z1) is out of view. The game projects the corners and looks at
// where they land on a 640x480 screen; corners behind the camera land anywhere, and big pieces
// of the room beside the player vanished. A box is out only if all of it is beyond one side.
static inline bool cull_box(uint32_t box, uint32_t view, uint32_t proj) {
    float m[12], b[6], p[4];
    for (int i = 0; i < 12; i++) m[i] = cull_f(view + i * 4);
    for (int i = 0; i < 6; i++) b[i] = cull_f(box + i * 4);
    for (int i = 0; i < 4; i++) p[i] = cull_f(proj + 4 + i * 4);
    int out[5] = {};
    for (int i = 0; i < 8; i++) {
        const float x = b[i & 1], y = b[2 + (i >> 1 & 1)], z = b[4 + (i >> 2)];
        const float vx = m[0] * x + m[1] * y + m[2] * z + m[3], vy = m[4] * x + m[5] * y + m[6] * z + m[7];
        const float vz = m[8] * x + m[9] * y + m[10] * z + m[11];
        const float cx = vx * p[0] + vz * p[1], cy = vy * p[2] + vz * p[3], w = -vz;
        const float wx = w * 1.45f, wy = w * 1.1f;   // 16:9 is 1.33 of the game's picture
        out[0] += cx < -wx; out[1] += cx > wx; out[2] += cy < -wy; out[3] += cy > wy; out[4] += w <= 0;
    }
    for (int o : out) if (o == 8) return true;
    return false;
}

// How far to the side of the camera's heading an object may be, seen from 20000 behind the
// camera: the games say 45 degrees. A corner of the picture is further round than that, and
// further still the more the camera looks down.
static inline float cull_angle(uint32_t view) {
    const float s = fabsf(cull_f(view + 36)), c = sqrtf(fmaxf(0.0f, 1.0f - s * s));
    return atan2f(0.86f, c - 0.5f * s) + 0.35f;
}
