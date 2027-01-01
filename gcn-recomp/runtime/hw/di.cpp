// DVD Interface: command execution against the ISO image, incl. audio stream commands.
#include "../runtime.h"
#include "../platform.h"

static PlatFile* g_iso;
static uint32_t g_disr, g_dicvr, g_cmd[3], g_dimar, g_dilen, g_dicr, g_diimm, g_dicfg;
static bool g_busy;

#include "dtk.h"
#include <algorithm>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <vector>
#include "../disc_files.h"

// The image is a plain .iso, or a CISO: a 0x8000-byte header -- "CISO", a little-endian
// block size, then one byte per block saying whether that block is stored -- followed by
// the stored blocks in order. A block that is not stored reads as zero. Dolphin writes
// CISO for the trailing zero space of a disc, which can be most of an image.
static uint32_t g_ciso_block;             // 0 for a plain .iso
static std::vector<int32_t> g_ciso_map;   // disc block -> stored block, -1 if absent

// An extracted disc: a folder with sys/ (boot.bin, bi2.bin, apploader.img, fst.bin,
// main.dol) and files/. Each file is served at the offset the disc's own tables give it.
struct DirFile { uint64_t off; uint32_t len; std::string path; PlatFile* f; bool tried; };
static std::vector<DirFile> g_dir;
static std::mutex g_dir_mutex;

static bool dir_read(uint64_t offset, uint8_t* p, uint32_t len) {
    memset(p, 0, len);  // padding between files reads as zero
    auto it = std::upper_bound(g_dir.begin(), g_dir.end(), offset,
                               [](uint64_t o, const DirFile& f) { return o < f.off; });
    if (it != g_dir.begin()) --it;
    bool ok = true;
    for (; it != g_dir.end() && it->off < offset + len; ++it) {
        const uint64_t a = std::max(offset, it->off), b = std::min<uint64_t>(offset + len, it->off + it->len);
        if (a >= b) continue;
        PlatFile* f;
        {
            std::lock_guard<std::mutex> lk(g_dir_mutex);
            if (!it->tried) {
                it->tried = true;
                it->f = plat_open_read(it->path.c_str());
                if (!it->f) fprintf(stderr, "[disc] missing file: %s\n", it->path.c_str());
                else if (getenv("GCN_DISC_LOG")) fprintf(stderr, "[disc] open %s\n", it->path.c_str());
            }
            f = it->f;
        }
        if (!f || !plat_read_at(f, a - it->off, p + (a - offset), (uint32_t)(b - a))) ok = false;
    }
    return ok;
}

static void dir_init(const std::string& root) {
    auto be = [](const uint8_t* q) { return (uint32_t)q[0] << 24 | (uint32_t)q[1] << 16 | (uint32_t)q[2] << 8 | q[3]; };
    auto slurp = [&](const char* rel) {
        std::vector<uint8_t> v;
        if (FILE* f = fopen((root + rel).c_str(), "rb")) {
            fseek(f, 0, SEEK_END); v.resize((size_t)ftell(f)); fseek(f, 0, SEEK_SET);
            if (fread(v.data(), 1, v.size(), f) != v.size()) v.clear();
            fclose(f);
        }
        return v;
    };
    std::vector<uint8_t> boot = slurp("/sys/boot.bin"), fst = slurp("/sys/fst.bin");
    if (boot.size() < 0x440 || fst.size() < 12) fatal("%s is not an extracted disc (sys/boot.bin, sys/fst.bin)", root.c_str());
    auto add = [&](uint64_t off, uint32_t len, const std::string& rel) { if (len) g_dir.push_back({off, len, root + rel, nullptr, false}); };
    add(0, 0x440, "/sys/boot.bin");
    add(0x440, 0x2000, "/sys/bi2.bin");
    add(be(&boot[0x424]), (uint32_t)fst.size(), "/sys/fst.bin");
    add(be(&boot[0x420]), (uint32_t)slurp("/sys/main.dol").size(), "/sys/main.dol");
    const uint32_t n = be(&fst[8]);
    if ((uint64_t)n * 12 > fst.size()) fatal("bad file table in %s", root.c_str());
    std::vector<std::pair<uint32_t, std::string>> stack{{n, "/files/"}};
    for (uint32_t i = 1; i < n; i++) {
        while (stack.size() > 1 && i >= stack.back().first) stack.pop_back();
        const uint8_t* e = &fst[i * 12];
        const size_t no = (size_t)n * 12 + (be(e) & 0xFFFFFF);
        std::string name;
        for (size_t k = no; k < fst.size() && fst[k]; k++) name.push_back((char)fst[k]);
        if (name.find_first_of("/\\:") != std::string::npos || name == "..") fatal("bad name in the file table of %s", root.c_str());
        if (e[0]) stack.push_back({be(e + 8), stack.back().second + name + "/"});
        else add(be(e + 4), be(e + 8), stack.back().second + name);
    }
    std::sort(g_dir.begin(), g_dir.end(), [](const DirFile& a, const DirFile& b) { return a.off < b.off; });
    LOG(LOG_DVD, "extracted disc %s: %zu files", root.c_str(), g_dir.size());
}

// What a game's own code put in (disc_files.h), past the end of any disc.
static constexpr uint64_t kPutBase = 0x60000000;
struct PutFile { std::string path; std::vector<uint8_t> data; uint64_t off; };
static std::vector<PutFile> g_put;

bool iso_read(uint64_t offset, void* dst, uint32_t len) {
    if (offset >= kPutBase) {
        memset(dst, 0, len);
        for (const PutFile& f : g_put) if (offset < f.off + f.data.size() && offset + len > f.off) {
            const uint64_t a = std::max(offset, f.off), b = std::min<uint64_t>(offset + len, f.off + f.data.size());
            memcpy((uint8_t*)dst + (a - offset), &f.data[(size_t)(a - f.off)], (size_t)(b - a));
        }
        return true;
    }
    if (!g_dir.empty()) return dir_read(offset, (uint8_t*)dst, len);
    if (!g_ciso_block) return plat_read_at(g_iso, offset, dst, len);
    uint8_t* p = (uint8_t*)dst;
    while (len) {
        const uint64_t blk = offset / g_ciso_block;
        const uint32_t off = (uint32_t)(offset % g_ciso_block);
        const uint32_t n = (uint32_t)std::min<uint64_t>(len, g_ciso_block - off);
        const int32_t stored = blk < g_ciso_map.size() ? g_ciso_map[blk] : -1;
        if (stored < 0) memset(p, 0, n);
        else if (!plat_read_at(g_iso, 0x8000 + (uint64_t)stored * g_ciso_block + off, p, n)) return false;
        p += n;
        offset += n;
        len -= n;
    }
    return true;
}

void di_init(const char* iso_path) {
    std::error_code ec;
    if (std::filesystem::is_directory(iso_path, ec)) { dir_init(iso_path); return; }
    g_iso = plat_open_read(iso_path);
    if (!g_iso) fatal("cannot open disc image %s", iso_path);
    uint8_t hdr[0x8000];
    if (plat_read_at(g_iso, 0, hdr, sizeof(hdr)) && memcmp(hdr, "CISO", 4) == 0) {
        g_ciso_block = (uint32_t)hdr[4] | ((uint32_t)hdr[5] << 8) | ((uint32_t)hdr[6] << 16) | ((uint32_t)hdr[7] << 24);
        if (!g_ciso_block) fatal("CISO image %s has a zero block size", iso_path);
        g_ciso_map.assign(sizeof(hdr) - 8, -1);
        int32_t stored = 0;
        for (size_t i = 0; i < g_ciso_map.size(); i++)
            if (hdr[8 + i] == 1) g_ciso_map[i] = stored++;
        LOG(LOG_DVD, "CISO image: %u-byte blocks, %d stored", g_ciso_block, stored);
    }
}

namespace disc {
void (*g_ready)();
void (*g_loaded)();
namespace {
struct Node { std::string name; bool dir = false; uint32_t off = 0, len = 0; std::vector<Node> kids; };
uint32_t be(const uint8_t* q) { return (uint32_t)q[0] << 24 | (uint32_t)q[1] << 16 | (uint32_t)q[2] << 8 | q[3]; }
void wb(std::vector<uint8_t>& v, uint32_t x) { for (int i = 24; i >= 0; i -= 8) v.push_back((uint8_t)(x >> i)); }
std::string low(std::string s) { for (char& c : s) if (c >= 'A' && c <= 'Z') c += 32; return s; }
Node g_root; bool g_read;
void need() {
    if (g_read) return;
    g_read = true; g_root.dir = true;
    uint8_t h[8]; if (!iso_read(0x424, h, 8)) return;
    const uint32_t len = be(h + 4); if (len < 12 || len > 0x1000000) return;
    std::vector<uint8_t> t(len); if (!iso_read(be(h), t.data(), len)) return;
    const uint32_t n = be(&t[8]); if ((uint64_t)n * 12 > len) return;
    std::function<void(Node&, uint32_t, uint32_t)> walk = [&](Node& d, uint32_t i, uint32_t end) {
        while (i < end && i < n) {
            const uint8_t* e = &t[i * 12]; Node k; k.dir = e[0] != 0; k.off = be(e + 4); k.len = be(e + 8);
            for (size_t o = (size_t)n * 12 + (be(e) & 0xFFFFFF); o < t.size() && t[o]; o++) k.name.push_back((char)t[o]);
            const uint32_t next = k.dir ? std::max(k.len, i + 1) : i + 1;
            if (k.dir) walk(k, i + 1, k.len);
            d.kids.push_back(std::move(k)); i = next;
        }
    };
    walk(g_root, 1, n);
}
Node* find(const std::string& path, Node** folder, std::string* leaf) {
    need(); Node* d = &g_root; size_t a = 0;
    for (;;) {
        const size_t b = path.find('/', a); const std::string part = low(path.substr(a, b == std::string::npos ? b : b - a)); Node* hit = nullptr;
        for (Node& k : d->kids) if (low(k.name) == part) hit = &k;
        if (b == std::string::npos) { if (folder) *folder = d; if (leaf) *leaf = path.substr(a); return hit; }
        if (!hit || !hit->dir) { if (folder) *folder = nullptr; return nullptr; }
        d = hit; a = b + 1;
    }
}
}  // namespace
bool read(const std::string& path, std::vector<uint8_t>* out) {
    Node* f = find(path, nullptr, nullptr); if (!f || f->dir) return false;
    out->assign(f->len, 0); return f->len == 0 || iso_read(f->off, out->data(), f->len);
}
void put(const std::string& path, std::vector<uint8_t> data) {
    Node* d = nullptr; std::string leaf; Node* f = find(path, &d, &leaf);
    if (!f) { if (!d) { fprintf(stderr, "[disc] no folder for %s\n", path.c_str()); return; } d->kids.push_back({leaf}); f = &d->kids.back(); }
    uint64_t at = kPutBase; for (const PutFile& q : g_put) at = std::max<uint64_t>(at, (q.off + q.data.size() + 0x7FFF) & ~0x7FFFull);
    f->off = (uint32_t)at; f->len = (uint32_t)data.size();
    g_put.push_back({path, std::move(data), at});
    if (getenv("GCN_DISC_LOG")) fprintf(stderr, "[disc] put %s: %u bytes\n", path.c_str(), f->len);
}
std::vector<std::string> list() {
    need(); std::vector<std::string> r;
    std::function<void(const Node&, const std::string&)> walk = [&](const Node& d, const std::string& at) { for (const Node& k : d.kids) if (k.dir) walk(k, at + k.name + "/"); else r.push_back(at + k.name); };
    walk(g_root, ""); return r;
}
uint32_t entry(const std::string& path) {
    need(); uint32_t n = 1, hit = 0xFFFFFFFF; const std::string want = low(path);
    std::function<void(const Node&, const std::string&)> walk = [&](const Node& d, const std::string& at) { for (const Node& k : d.kids) { if (!k.dir && low(at + k.name) == want) hit = n; n++; if (k.dir) walk(k, at + k.name + "/"); } };
    walk(g_root, ""); return hit;
}
std::vector<uint8_t> table() {
    std::vector<uint8_t> t; if (g_put.empty()) return t;
    struct E { uint32_t a, b, c; }; std::vector<E> e; std::vector<uint8_t> names;
    std::function<void(const Node&, uint32_t)> walk = [&](const Node& d, uint32_t me) {
        for (const Node& k : d.kids) {
            const uint32_t i = (uint32_t)e.size(); e.push_back({(k.dir ? 1u << 24 : 0u) | (uint32_t)names.size(), k.dir ? me : k.off, k.len});
            names.insert(names.end(), k.name.begin(), k.name.end()); names.push_back(0);
            if (k.dir) { walk(k, i); e[i].c = (uint32_t)e.size(); }
        }
    };
    e.push_back({1u << 24, 0, 0}); walk(g_root, 0); e[0].c = (uint32_t)e.size();
    for (const E& q : e) { wb(t, q.a); wb(t, q.b); wb(t, q.c); }
    t.insert(t.end(), names.begin(), names.end()); while (t.size() & 31) t.push_back(0);
    return t;
}
}  // namespace disc

static void di_update_irq() {
    bool irq = ((g_disr & 0x10) && (g_disr & 0x08)) || ((g_disr & 0x04) && (g_disr & 0x02)) ||
               ((g_disr & 0x40) && (g_disr & 0x20)) || ((g_dicvr & 0x04) && (g_dicvr & 0x02));
    pi_set_interrupt(INT_DI, irq);
}

static void di_complete() {
    g_busy = false;
    g_dicr &= ~1u;
    g_disr |= 0x10;  // TCINT
    di_update_irq();
}

static void di_execute() {
    uint32_t cmd = g_cmd[0] >> 24;
    uint64_t delay = TB_FREQ / 10000;  // 100us base latency
    switch (cmd) {
    case 0xA8: {
        uint32_t sub = (g_cmd[0] >> 16) & 0xFF;
        uint64_t offset = sub == 0x40 ? 0 : (uint64_t)g_cmd[1] << 2;
        uint32_t len = g_dilen;
        LOG(LOG_DVD, "read off=%09llX len=%X -> %08X", (unsigned long long)offset, len, g_dimar);
        const uint32_t fit = dma_fit("DVD", g_dimar, len);
        debug_guest_check("before DVD read");
        if (fit && !iso_read(offset, phys_ptr(g_dimar), fit))
            LOG(LOG_DVD, "read past end of image");
        debug_guard_dma("DVD read", g_dimar, len);
        debug_guest_check("after DVD read");
        g_dimar += len;
        g_dilen = 0;
        delay += (uint64_t)len * TB_FREQ / (64 << 20);  // ~64MB/s
        break;
    }
    case 0x12: {  // inquiry
        static const uint8_t inq[0x20] = {0x00, 0x00, 0x00, 0x02, 0x20, 0x06, 0x05, 0x26, 0x41};
        memcpy(phys_ptr(g_dimar), inq, dma_fit("DVD inquiry", g_dimar, sizeof(inq)));
        g_dimar += 0x20;
        g_dilen = 0;
        break;
    }
    case 0xAB: break;  // seek
    case 0xE0: g_diimm = 0; break;  // request error: none
    case 0xE1: {  // audio stream
        std::lock_guard<std::mutex> lk(g_dtk_mutex);
        uint32_t sub = (g_cmd[0] >> 16) & 0xFF;
        if (sub == 0x00) {
            uint64_t off = (uint64_t)g_cmd[1] << 2;
            uint32_t len = g_cmd[2];
            LOG(LOG_DVD, "stream queue off=%llX len=%X", (unsigned long long)off, len);
            if (len == 0) g_dtk.stop_at_end = true;
            else if (!g_dtk.playing || g_dtk.len == 0) {
                g_dtk.start = g_dtk.cur = off; g_dtk.len = len; g_dtk.playing = true;
                memset(g_dtk.hist, 0, sizeof(g_dtk.hist));
                g_dtk.next_start = off; g_dtk.next_len = len; g_dtk.stop_at_end = false;
            } else {
                g_dtk.next_start = off; g_dtk.next_len = len; g_dtk.stop_at_end = false;
            }
        } else if (sub == 0x01) {
            LOG(LOG_DVD, "stream cancel");
            g_dtk.playing = false; g_dtk.len = 0;
        }
        break;
    }
    case 0xE2: {  // stream status
        std::lock_guard<std::mutex> lk(g_dtk_mutex);
        uint32_t sub = (g_cmd[0] >> 16) & 0xFF;
        switch (sub) {
        case 0x00: g_diimm = g_dtk.playing ? 1 : 0; break;
        case 0x01: g_diimm = (uint32_t)((g_dtk.cur & ~0x7FFFull) >> 2); break;
        case 0x02: g_diimm = (uint32_t)(g_dtk.start >> 2); break;
        case 0x03: g_diimm = (uint32_t)g_dtk.len; break;
        }
        break;
    }
    case 0xE3: break;  // stop motor
    case 0xE4: LOG(LOG_DVD, "audio buffer config %08X", g_cmd[0]); break;
    default:
        LOG(LOG_DVD, "unknown DI command %08X %08X %08X", g_cmd[0], g_cmd[1], g_cmd[2]);
        break;
    }
    g_busy = true;
    event_schedule_in(delay, di_complete);
}

uint32_t di_read32(uint32_t off) {
    switch (off) {
    case 0x00: return g_disr;
    case 0x04: return g_dicvr;
    case 0x08: return g_cmd[0];
    case 0x0C: return g_cmd[1];
    case 0x10: return g_cmd[2];
    case 0x14: return g_dimar;
    case 0x18: return g_dilen;
    case 0x1C: return g_dicr;
    case 0x20: return g_diimm;
    case 0x24: return g_dicfg;
    }
    return 0;
}

void di_write32(uint32_t off, uint32_t v) {
    switch (off) {
    case 0x00:
        g_disr = (g_disr & ~0x2Au) | (v & 0x2A);           // masks
        g_disr &= ~(v & 0x54);                             // write-1-to-clear ints
        if (v & 1) g_disr |= 0x40;                         // break request -> BRKINT
        di_update_irq();
        break;
    case 0x04:
        g_dicvr = (g_dicvr & ~0x2u) | (v & 0x2);
        g_dicvr &= ~(v & 0x4);
        di_update_irq();
        break;
    case 0x08: g_cmd[0] = v; break;
    case 0x0C: g_cmd[1] = v; break;
    case 0x10: g_cmd[2] = v; break;
    case 0x14: g_dimar = v & 0x03FFFFE0; break;
    case 0x18: g_dilen = v & ~0x1Fu; break;
    case 0x1C:
        g_dicr = v & 7;
        if ((v & 1) && !g_busy) di_execute();
        break;
    case 0x20: g_diimm = v; break;
    case 0x24: g_dicfg = v; break;
    }
}
