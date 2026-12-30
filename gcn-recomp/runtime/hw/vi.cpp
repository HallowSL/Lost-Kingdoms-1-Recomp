// Video Interface: retrace interrupts and framebuffer registers.
#include "../runtime.h"
#include <algorithm>
#include <atomic>
#include <mutex>

namespace gx { extern std::atomic<uint32_t> g_frames_submitted; }
uint32_t vi_display_height();

static uint16_t g_vi[0x80];
static uint64_t g_frame_start;
static constexpr uint64_t FIELD_TICKS = (uint64_t)(TB_FREQ / 59.94);
std::atomic<uint32_t> g_vi_retrace_count{0};
std::atomic<uint32_t> g_vi_xfb_addr{0};

static void vi_update_irq() {
    bool any = false;
    for (int i = 0; i < 4; i++) {
        uint16_t hi = g_vi[(0x30 + 4 * i) >> 1];
        if ((hi & 0x8000) && (hi & 0x1000)) any = true;
    }
    pi_set_interrupt(INT_VI, any);
}

// Which field of an interlaced frame is being scanned out: 0 the first, 1 the second.
static int g_field;

static bool vi_progressive() { return (g_vi[0x02 >> 1] >> 2) & 1; }

// ---- pictures the CPU drew ----
// The renderer never writes the external framebuffers in RAM, so a framebuffer whose bytes
// change while it is the one scanned out, with no display copy lately, was drawn by the
// CPU. Bytes that have not changed are left alone: between two display copies, or on a
// paused game, RAM still holds whatever the last movie left there.
static std::mutex g_ram_frame_mutex;
static RamFrame g_ram_frame;
static bool g_ram_frame_new;

bool vi_take_ram_frame(RamFrame& out) {
    std::lock_guard<std::mutex> lk(g_ram_frame_mutex);
    if (!g_ram_frame_new) return false;
    g_ram_frame_new = false;
    std::swap(out, g_ram_frame);
    return true;
}

static uint32_t fb_address(int reg) {
    const uint32_t v = ((uint32_t)g_vi[reg >> 1] << 16) | g_vi[(reg + 2) >> 1];
    return (g_vi[0x1C >> 1] & 0x1000) ? (v & 0xFFFFFF) << 5 : v & 0xFFFFFF;  // the top field's page bit serves both
}

static void ram_frame_check() {
    struct Seen { uint32_t addr; uint64_t hash; };
    static Seen seen[8];
    static int next_seen;
    static uint32_t last_copies, retraces_since_copy;
    const uint32_t copies = gx::g_frames_submitted.load();
    if (copies != last_copies) { last_copies = copies; retraces_since_copy = 0; }
    else if (retraces_since_copy < 1000) retraces_since_copy++;

    const uint32_t w = ((g_vi[0x48 >> 1] >> 8) & 0x7F) * 16, stride = (g_vi[0x48 >> 1] & 0xFF) * 32;
    const uint32_t h = vi_display_height();
    const bool prog = vi_progressive();
    const uint32_t top = fb_address(0x1C), bottom = prog ? top + stride : fb_address(0x24);
    const uint32_t field_stride = prog ? stride * 2 : stride;
    if (!w || !stride || h < 2 || h > 576 || w > 720) return;
    const uint64_t reach = (uint64_t)std::max(top, bottom) + (uint64_t)field_stride * (h / 2);
    if (!top || !bottom || reach > RAM_SIZE) return;

    uint64_t hash = 1469598103934665603ull;
    for (uint32_t y = 0; y < h; y += 3) {
        const uint8_t* p = phys_ptr(((y & 1) ? bottom : top) + (y / 2) * field_stride);
        for (uint32_t x = (y * 8) % 32; x + 8 <= w * 2; x += 32) {
            uint64_t v;
            memcpy(&v, p + x, 8);
            hash = (hash ^ v) * 1099511628211ull;
            hash ^= hash >> 29;
        }
    }
    Seen* s = nullptr;
    for (auto& e : seen) if (e.addr == top) s = &e;
    if (!s) {
        s = &seen[next_seen++ % 8];
        *s = {top, hash};
        return;
    }
    if (s->hash == hash) return;
    s->hash = hash;
    if (retraces_since_copy < 3) return;
    std::lock_guard<std::mutex> lk(g_ram_frame_mutex);
    g_ram_frame.w = w;
    g_ram_frame.h = h;
    g_ram_frame.yuyv.resize((size_t)w * h * 2);
    for (uint32_t y = 0; y < h; y++)
        memcpy(&g_ram_frame.yuyv[(size_t)y * w * 2], phys_ptr(((y & 1) ? bottom : top) + (y / 2) * field_stride), w * 2);
    g_ram_frame_new = true;
}

static void vi_retrace() {
    g_frame_start = now_ticks();
    g_field = vi_progressive() ? 0 : g_field ^ 1;
    g_vi_retrace_count++;
    uint32_t tfbl = ((uint32_t)g_vi[0x1C >> 1] << 16) | g_vi[0x1E >> 1];
    g_vi_xfb_addr = (tfbl & 0x10000000) ? ((tfbl & 0xFFFFFF) << 5) : (tfbl & 0xFFFFFF);
    ram_frame_check();
    // GCN_RAMSNAP_FIELDS=<n>,<n>...: the guest's RAM at those fields, as ram_<n>.bin.
    static const char* snaps = getenv("GCN_RAMSNAP_FIELDS");
    if (snaps) {
        const uint32_t n = g_vi_retrace_count.load();
        for (const char* q = snaps; *q;) {
            char* e;
            const uint32_t want = (uint32_t)strtoul(q, &e, 10);
            if (want == n) {
                char path[64];
                snprintf(path, sizeof path, "ram_%u.bin", n);
                if (FILE* f = fopen(path, "wb")) { fwrite(phys_ptr(0), 1, RAM_SIZE, f); fclose(f); }
            }
            if (e == q) break;
            q = *e == ',' ? e + 1 : e;
        }
    }
    // Raise display interrupts 0 and 1 if enabled.
    for (int i = 0; i < 2; i++) {
        uint16_t& hi = g_vi[(0x30 + 4 * i) >> 1];
        if (hi & 0x1000) hi |= 0x8000;
    }
    vi_update_irq();
    event_schedule(g_frame_start + FIELD_TICKS, vi_retrace);
}

void vi_init() {
    event_schedule_in(FIELD_TICKS, vi_retrace);
}

// The lines the VI scans out: ACV per field, two fields unless progressive (DCR.NIN).
uint32_t vi_display_height() {
    uint32_t acv = (g_vi[0x00 >> 1] >> 4) & 0x3FF;
    return vi_progressive() ? acv : acv * 2;
}

// Where the beam is, as the VI counts it: (vertical << 16) | horizontal, both from 1. A
// line is two half-lines of HLW (HTR0) horizontal counts each, and a field is 525 half-lines
// (524 progressive). An interlaced frame counts its lines through both fields, 1..525, so
// the second field starts half way along line 263 -- where the SDK puts the display
// interrupt that marks it, and how VIGetNextField tells the fields apart. Counting each
// field from line 1 with the horizontal count fixed at 1 made every field the first, and
// a movie player that waits for the second to start never did.
static uint32_t beam_position() {
    uint32_t hlw = g_vi[0x06 >> 1] & 0x1FF;
    if (!hlw) hlw = 429;
    uint64_t per_field = (uint64_t)(vi_progressive() ? 524 : 525) * hlw;
    uint64_t t = std::min<uint64_t>(now_ticks() - g_frame_start, FIELD_TICKS - 1);
    uint64_t pos = g_field * per_field + t * per_field / FIELD_TICKS;
    return (uint32_t)((pos / (2 * hlw) + 1) << 16 | (pos % (2 * hlw) + 1));
}

uint16_t vi_read16(uint32_t off) {
    off &= 0xFF;
    switch (off) {
    case 0x2C: return (uint16_t)(beam_position() >> 16);  // DPV: vertical count, 1-based
    case 0x2E: return (uint16_t)beam_position();          // DPH: horizontal count, 1-based
    case 0x6E: return 0;  // DTV status: no component cable
    default: return g_vi[off >> 1];
    }
}

void vi_write16(uint32_t off, uint16_t v) {
    off &= 0xFF;
    if (getenv("GCN_VILOG") && off < 0x40 && g_vi[off >> 1] != v) fprintf(stderr, "[vi] reg %02X = %04X\n", off, v);
    g_vi[off >> 1] = v;
    if (off >= 0x30 && off < 0x40) vi_update_irq();
}
