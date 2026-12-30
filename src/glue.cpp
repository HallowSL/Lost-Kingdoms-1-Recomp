// Lost Kingdoms: the mouse camera and our row in the Options menu (host_ui.h). Called from
// recomp/patches.txt, on the guest thread.
#include "recomp.h"
#include "host_ui.h"
#include "cull.h"
#include "freecam.h"
#include <algorithm>
#include <cmath>
extern "C" {
void fn_80057BD0(CPU* c);
void fn_80057BA4(CPU* c);
}
static const bool s_row = [] {
    host_ui::g_row = {36, 226, 152, 48, 26, 0x1E7A32F0, 0x1E7A3240, 0x8E2A2AF0, 0x8E2A2A40, 0xE8E8E8FF, 0xFFFFFFFF, 25, true, "PC Settings"};
    host_ui::g_cpu_scale = 2.0;
    static const char* const outfits[] = {"Red (original)", "Blue", "Green", "Yellow"};
    host_ui::Choice& c = host_ui::g_choices[0];
    c.key = "outfit"; c.label = "Katia's outfit"; c.names = outfits; c.count = 4;
    host_ui::g_choices_note = "The colours of the two-player mode. Changes at once.";
    return true;
}();
static float ldf(CPU* c, uint32_t a) { return (float)LDF32(a); }

// Before the camera eases towards its target angles (0x8000DF88): r13-32120 the target,
// r13-32760 the camera; pitch, yaw at +20, +24 of the first and +24, +28 of the second, the
// target's distance at +32. Turning both keeps the picture under the hand.
extern "C" void lk_camera(CPU* c) {
    float yaw, pitch, wheel;
    const uint8_t mode = LD8(0x80173B18u);   // 3, 7: the camera is not the player's
    if (mode == 3 || mode == 7 || !host_ui::take_mouse(&yaw, &pitch, &wheel)) return;
    const uint32_t t = LD32(c->r[13] - 32120), cam = LD32(c->r[13] - 32760);
    if (t < 0x80000000u || cam < 0x80000000u) return;
    if (yaw != 0.0f) {
        auto wrap = [](float a) { return a - 6.28318531f * floorf((a + 3.14159265f) / 6.28318531f); };
        STF32(t + 24, wrap(ldf(c, t + 24) + yaw));
        STF32(cam + 28, wrap(ldf(c, cam + 28) + yaw));
    }
    if (pitch != 0.0f) {
        const float p = ldf(c, t + 20), n = std::clamp(p + pitch, 0.3f, 1.35f);
        STF32(t + 20, n);
        STF32(cam + 24, std::clamp(ldf(c, cam + 24) + n - p, 0.3f, 1.35f));
    }
    // The game knows three distances and returns to the middle one from anything else, so the
    // wheel steps between them.
    static float turned;
    turned += wheel;
    if (mode == 0 && fabsf(turned) >= 1.0f) {
        float d[3] = {ldf(c, c->r[2] - 32464), ldf(c, c->r[2] - 32420), ldf(c, c->r[2] - 32416)};
        std::sort(d, d + 3);
        const int at = ldf(c, t + 32) == d[0] ? 0 : ldf(c, t + 32) == d[2] ? 2 : 1;
        STF32(t + 32, d[std::clamp(at + (turned > 0 ? -1 : 1), 0, 2)]);
        turned = 0;
    }
}

// Every frame of the Options screen (0x80051138). r13-31948: the menu, its cursor at +6 and
// the item the cursor is on at +8; five rows at the title, four in a level.
extern "C" void lk_options(CPU* c) {
    static bool was;
    const uint32_t m = LD32(c->r[13] - 31948);
    const uint8_t scene = LD8(0x80173B18u + 9);
    const bool focus = host_ui::options_tick((int16_t)LD16(m + 6), scene == 3 || scene == 4 ? 4 : 3);
    if (focus == was) return;
    was = focus;
    const CPU keep = *c;
    const uint32_t item = LD16(m + 8);
    c->r[3] = m + item * 100 + 24; c->r[4] = focus ? 7 : 6; c->r[5] = 0; fn_80057BD0(c);
    c->r[3] = m + item * 44 + 8824; c->r[4] = focus ? 3 : 2; c->r[5] = 0; fn_80057BA4(c);
    *c = keep;
}

// The list of what to draw is about to be made (0x8001D2A4): the angle it goes by.
// The free camera leaves nothing out, however far.
extern "C" void lk_draw_list(CPU* c) {
    const bool free = host_ui::free_on();
    STF32(0x802CA81Cu, free ? 4.0f : cull_angle(LD32(c->r[13] - 32760) + 176));
    STF32(0x802CA868u, free ? 1e14f : 1e10f);
}

// The view is about to be built (0x8000E10C): from the free camera, if there is one. What the
// instruction reads is whether a shake or a scripted move has the camera instead.
extern "C" uint32_t lk_view(CPU* c) { return free_camera(LD32(c->r[13] - 32760), 0, 24) ? 0u : LD8(c->r[5]); }

// Whether to leave out the sky, about to be drawn (0x8001EDD0).
extern "C" uint32_t lk_no_sky(void) { return host_ui::free_no_sky(); }

// Whether to pass the world's updates by this frame (0x80049990).
extern "C" uint32_t lk_frozen(void) { return host_ui::free_frozen(); }

// Is this object's box out of view? (0x8003F5A0)
extern "C" void lk_box_out(CPU* c) {
    c->r[3] = !host_ui::free_on() && cull_box(c->r[3] + 100, LD32(c->r[13] - 32760) + 176, 0x80160000u + 21840);
}

// A record by its number, out of 768 searched from the start (0x800404D8). Called hundreds of
// times a frame, it was three quarters of all the game's work, and at the clock's flat charge
// for a loop's turn it ran the console out of time and the frame rate down.
extern "C" void lk_find(CPU* c) {
    uint32_t id = c->r[3] & 0xFFFFu;
    // The records are textures. Katia's is 0 and her outfits for the two-player mode are 1 to
    // 3, always loaded; that mode (the byte) sees to its own.
    if (id == 0 && LD8(0x80173B18u + 6) == 0) id = (uint32_t)host_ui::g_choices[0].value.load();
    uint32_t a = 0x80160000u + 21896;
    for (int i = 0; i < 768; i++, a += 68)
        if (LD32(a + 8) == id && LD32(a) != 0) { c->r[3] = a; return; }
    c->r[3] = 0;
}
