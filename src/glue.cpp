// Lost Kingdoms: the mouse camera and our row in the Options menu (host_ui.h). Called from
// recomp/patches.txt, on the guest thread.
#include "recomp.h"
#include "host_ui.h"
#include "cull.h"
#include "freecam.h"
#include "person.h"
#include <algorithm>
#include <cmath>
extern "C" {
void fn_80057BD0(CPU* c);
void fn_80057BA4(CPU* c);
void fn_8005EB4C(CPU* c);
void fn_80040440(CPU* c);
void fn_800DE090(CPU* c);
void fn_800DE34C(CPU* c);
}
// Which card numbers there are is written into the game in some forty places, each a table of
// where to go for 0 to 60. The numbers given to custom cards go where the others do.
static void lk_slots() {
    static const int gap[] = {6, 7, 8, 9, 14, 17, 19, 26, 29, 30, 37, 52, 60};
    for (uint32_t a = 0x80110000u; a < 0x80130000u; a += 4) {
        const uint32_t no = LD32(a + 24), yes = LD32(a + 4);
        if (yes >> 20 != 0x800 || no >> 20 != 0x800 || no == yes) continue;
        bool table = true;
        for (int i = 1, g = 0; i <= 60 && table; i++) { const bool hole = g < 13 && gap[g] == i; if (hole) g++; table = LD32(a + i * 4) == (hole ? no : yes); }
        if (table) for (const lk2::Placed& p : custom::s_gave.cards) if (p.slot <= 60) ST32(a + p.slot * 4, yes);
    }
}
#define SETF(c, n, v) ((c)->f[n].d = (c)->ps1[n] = (v))
// A texture's record, as the game makes them (0x800A09BC).
static uint32_t lk_texture(CPU* c, uint32_t rec, uint32_t g) {
    const CPU keep = *c; const uint8_t wrap = LD8(g + 20), lod = LD8(g + 21);
    ST32(rec, 1); ST32(rec + 8, LD16(g + 8)); ST32(rec + 12, LD16(g + 12)); ST32(rec + 16, LD16(g + 14)); ST32(rec + 20, g);
    c->r[3] = rec + 24; c->r[4] = g + 32; c->r[5] = LD16(g + 12); c->r[6] = LD16(g + 14); c->r[7] = LD8(g + 10); c->r[8] = wrap >> 6; c->r[9] = wrap >> 4 & 3; c->r[10] = (lod & 15) != 0; fn_800DE090(c);
    if (lod & 15) { c->r[3] = rec + 24; c->r[4] = lod >> 5; c->r[5] = lod >> 4 & 1; c->r[6] = 1; c->r[7] = 1; c->r[8] = 0; SETF(c, 1, 0.0); SETF(c, 2, lod & 15); SETF(c, 3, 0.0); fn_800DE34C(c); }
    *c = keep; return rec;
}
static const bool s_row = [] {
    host_ui::g_row = {36, 226, 152, 48, 26, 0x1E7A32F0, 0x1E7A3240, 0x8E2A2AF0, 0x8E2A2A40, 0xE8E8E8FF, 0xFFFFFFFF, 25, true, "PC Settings"};
    host_ui::g_cpu_scale = 2.0;
    static const char* const outfits[] = {"Red (original)", "Blue", "Green", "Yellow"};
    host_ui::Choice& c = host_ui::g_choices[0];
    c.key = "outfit"; c.label = "Katia's outfit"; c.names = outfits; c.count = 4;
    static const char* const who[] = {"Katia"};
    host_ui::Choice& w = host_ui::g_choices[1];
    w.key = "character"; w.label = "Play as"; w.names = who; w.count = 1;
    host_ui::g_choices_note = "The colours of the two-player mode. Changes at once.";
    host_ui::g_early = [] {
        host_ui::Choice& c = host_ui::g_choices[1]; custom::early(1, c);
        if (c.count < 2) c.count = 0; else host_ui::g_choices_note = "Both change at once, and in the story's scenes too.";
        person::G = {1, "katia", fn_80040440, lk_texture};
    };
    disc::g_ready = [] { custom::install(); };
    disc::g_loaded = lk_slots;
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
    custom::give(c, 0x8019DBB8u, 119, fn_8005EB4C); person::frame(c);
    const bool free = host_ui::free_on();
    STF32(0x802CA81Cu, free ? 4.0f : cull_angle(LD32(c->r[13] - 32760) + 176));
    STF32(0x802CA868u, free ? 1e14f : 1e10f);
}

// A model is about to be drawn (0x8001CE98; obj: what has it): the player's own, or theirs in
// a shop or a scene. In the two-player mode only player one is changed.
extern "C" uint32_t lk_model(CPU* c, uint32_t h, uint32_t obj) {
    const int pick = host_ui::g_choices[1].value; if (pick < 1) return h;
    const lk2::Mod* m = custom::person(pick - 1); const person::Who katia{"katia"};
    return m ? person::swap(c, h, obj == 0x80187740u, "katia", katia, {"", m}, LD8(0x80173B18u + 6) == 0) : h;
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
    if (id >= person::kIds) { auto it = person::s_tex.find(id); c->r[3] = it == person::s_tex.end() ? 0 : it->second; return; }
    // The records are textures. Katia's is 0 and her outfits for the two-player mode are 1 to
    // 3, always loaded; that mode (the byte) sees to its own.
    if (id == 0 && LD8(0x80173B18u + 6) == 0) id = (uint32_t)host_ui::g_choices[0].value.load();
    uint32_t a = 0x80160000u + 21896;
    for (int i = 0; i < 768; i++, a += 68)
        if (LD32(a + 8) == id && LD32(a) != 0) { c->r[3] = a; return; }
    c->r[3] = 0;
}
