// Who the player is seen as, wherever the player is seen. Every copy of the player's own model
// that the games have - in levels, battles, shops and the story's scenes - hangs on one
// skeleton. As one is about to be drawn, another model made for the same skeleton is drawn in
// its place, from memory past the console's own, so that the change shows at once anywhere.
#pragma once
#include <array>
#include <cmath>

#include "custom.h"
#include "runtime.h"

namespace person {
using namespace lk2;
struct Game {
    int game; const char* rig;                       // the player's own skeleton: "game/ptm/c001.ptm" or Katia's
    void (*fix)(CPU*);                               // the game's: a model's offsets into addresses. r3: it
    uint32_t (*texture)(CPU*, uint32_t rec, uint32_t gtx);   // makes a record of a texture; rec: room for it
};
static Game G;
static constexpr uint32_t kFrom = 0x81900000u, kTo = 0x81FFFF00u, kIds = 0xF000u;
static uint32_t s_at = kFrom, s_id = kIds; static int s_rest;
static std::map<uint32_t, uint32_t> s_tex;           // number: its record

// Whose model: one of the game's own files, or a mod.
struct Who { std::string file; const Mod* mod = nullptr; bool operator<(const Who& o) const { return std::tie(file, mod) < std::tie(o.file, o.mod); } bool operator==(const Who& o) const { return file == o.file && mod == o.mod; } };
static bool read(const std::string& p, Bytes* b) { return disc::read(p, b); }
static const Creature* rig(const std::string& path) {
    static std::map<std::string, Creature> have; auto it = have.find(path);
    if (it == have.end()) { Creature c; std::string why; if (!read_rig(read, path, &c, &why)) { fprintf(stderr, "[person] %s\n", why.c_str()); c = {}; } it = have.emplace(path, std::move(c)).first; }
    return it->second.model.bones.empty() ? nullptr : &it->second;
}
struct Body { Model model; std::map<uint16_t, uint32_t> ids; bool ok = false; };

static uint32_t room(size_t n) { const uint32_t a = (s_at + 31) & ~31u; if (a + n > kTo) return 0; s_at = a + (uint32_t)n; return a; }
static void put(uint32_t a, const Bytes& b) { memcpy(phys_ptr(a), b.data(), b.size()); }

// Someone on a skeleton, with the textures already in memory.
static std::map<std::pair<Who, std::string>, Body> s_body;
static std::map<std::tuple<Who, std::string, uint64_t>, uint32_t> s_model;
static const Body& body(CPU* c, const Who& w, const std::string& on) {
    Body& b = s_body[{w, on}]; if (b.ok || !b.model.head[0] && !b.model.bones.empty()) return b;
    b.model.bones.resize(1);   // tried
    const Creature* r = rig(on); if (!r) return b;
    Mod m; if (w.mod) m = *w.mod; else { m.game = G.game; m.character = true; m.mesh = w.file; m.rig = on; }
    const std::string own = G.game == 1 ? std::string(G.rig) : m.rig;
    std::string why; std::vector<Texture> tex; Model made;
    if (own != on) {
        // Made for another skeleton. If it was fitted to that by hand, go by how it came out.
        if (m.mesh.empty()) m.mesh = own;
        else if (m.mapped) { const Creature* o = rig(own); Creature k; if (!o || !build(m, read, *o, 1, &k.model, &k.tex, &why)) { fprintf(stderr, "[person] %s\n", why.c_str()); return b; } Mod n; n.game = m.game; n.character = true; n.mesh = "own"; n.own = from_creature(k); m = n; }
        m.mapped = false;
    }
    if (!build(m, read, *r, (uint16_t)s_id, &made, &tex, &why)) { fprintf(stderr, "[person] %s\n", why.c_str()); return b; }
    for (const Texture& t : tex) {
        const uint32_t rec = room(96), g = room(t.raw.size()); if (!rec || !g) { s_rest = 4; return b; }
        memset(phys_ptr(rec), 0, 96); put(g, t.raw); s_tex[t.id] = G.texture(c, rec, g); s_id = t.id + 1u;
    }
    b.model = std::move(made); b.ok = true;
    return b;
}

static V3 vec(uint32_t a) { return {(float)LDF32(a), (float)LDF32(a + 4), (float)LDF32(a + 8)}; }
// A model of the game's in memory, as it was in its file.
static bool lift(uint32_t h, Model* m) {
    const uint32_t size = LD32(h), n = LD32(h + 8); if (size < 64 || size > 0x80000) return false;
    Bytes b(phys_ptr(h), phys_ptr(h) + size); auto back = [&](size_t at) { const uint32_t v = rd32(&b[at]); if (v < h || v - h > size) return false; wr32(&b[at], v - h); return true; };
    if (32 + n * 96 > size) return false; const size_t lists = G.game == 1 ? 24 : 40;
    for (uint32_t i = 0; i < n; i++) { const size_t r = 32 + i * 96; for (int k : {52, 60, 68, 76, 84}) if (!back(r + k)) return false; const uint32_t d = rd32(&b[r + 52]); for (uint32_t k = 0; k < rd16(&b[r + 48]); k++) { if (d + k * 64 + 64 > size || !back(d + k * 64 + lists) || !back(d + k * 64 + lists + 4)) return false; } }
    std::string why; return read_model(b, m, &why);
}
// Which of a skeleton's bones each of a model's in memory is, or nothing if it isn't that skeleton.
static std::vector<int> match(uint32_t h, const Creature& r) {
    const size_t n = LD32(h + 8), want = r.model.bones.size(); if (n < want || n > want + 2) return {};
    std::vector<int> to(n, -1); std::vector<char> used(want, 0);
    for (int pass = 0; pass < 2; pass++) for (size_t j = 0; j < n; j++) if (to[j] < 0) {
        const V3 p = vec(h + 32 + (uint32_t)j * 96), t = vec(h + 48 + (uint32_t)j * 96);
        auto good = [&](size_t i) { return !used[i] && len(r.model.bones[i].pos - p) < 0.6f && (pass || len(r.model.bones[i].rot - t) < 0.06f); };
        size_t i = j; if (i >= want || !good(i)) { i = 0; while (i < want && !good(i)) i++; } if (i < want) { to[j] = (int)i; used[i] = 1; }
    }
    for (char u : used) if (!u) return {};
    return to;
}
static bool wears(uint32_t h, uint32_t tex) {        // does any part of it use this texture?
    const uint32_t n = LD32(h + 8);
    for (uint32_t i = 0; i < n; i++) { const uint32_t r = h + 32 + i * 96, d = LD32(r + 52); for (uint32_t k = 0; k < LD16(r + 48); k++) if (LD16(d + k * 64 + (G.game == 1 ? 4 : 12)) == tex) return true; }
    return false;
}

// Each frame, before anything is drawn.
static void frame(CPU*) { if (s_rest && --s_rest == 0) { s_body.clear(); s_model.clear(); s_tex.clear(); s_at = kFrom; s_id = kIds; } }

// h: the model about to be drawn. player: it is the player in play, on the skeleton `on` and
// looking like `as` already; anything else is looked at to see whether it's a copy of them.
static uint32_t swap(CPU* c, uint32_t h, bool player, const std::string& on, const Who& as, const Who& want, bool others) {
    if (s_rest || h < 0x80000000u || h >= 0x81800000u) return h;
    const std::string sk = player ? on : std::string(G.rig); const Who now = player ? as : Who{G.rig};
    if (now == want || (!player && !others)) return h;
    const Creature* r = rig(sk); if (!r) return h;
    const uint32_t n = LD32(h + 8); if (n < r->model.bones.size() || n > r->model.bones.size() + 2) return h;
    uint64_t id = 1469598103934665603ull; for (uint32_t i = 0; i < n; i++) for (int k = 0; k < 6; k++) id = (id ^ LD32(h + 32 + i * 96 + (k < 3 ? k * 4 : k * 4 + 4))) * 1099511628211ull;
    static std::map<std::pair<std::string, uint64_t>, std::vector<int>> seen; auto s = seen.find({sk, id});
    if (s == seen.end()) s = seen.emplace(std::make_pair(sk, id), match(h, *r)).first;
    if (s->second.empty() || (!player && !wears(h, 0))) return h;
    const auto key = std::make_tuple(want, sk, id); if (auto it = s_model.find(key); it != s_model.end()) return it->second ? it->second : h;
    const Body& b = body(c, want, sk); if (s_rest) return h;
    uint32_t& out = s_model[key]; out = 0; if (!b.ok) return h;
    // The same model, with its bones in this one's order, and whatever this one has on bones of its own.
    Model m = b.model; const std::vector<int>& to = s->second; std::vector<int> from(r->model.bones.size()); std::vector<Bone> bones(n); bool more = false;
    for (uint32_t j = 0; j < n; j++) { Bone& q = bones[j]; memcpy(q.raw, phys_ptr(h + 32 + j * 96), 96); q.raw[0x59] = 0; q.pos = rdv(q.raw); q.rot = rdv(q.raw + 16); q.rest = euler(q.rot, q.pos); if (to[j] >= 0) from[to[j]] = (int)j; else more = true; }
    m.bones = bones; for (Vertex& v : m.verts) v.bone = from[v.bone];
    if (Model x; more && lift(h, &x)) { std::map<int, int> nv, nm; for (const Triangle& t : x.tris) { bool mine = true; for (int v : t.v) mine &= to[x.verts[v].bone] < 0; if (!mine) continue; Triangle q = t; for (int& v : q.v) { auto a = nv.emplace(v, (int)m.verts.size()); if (a.second) m.verts.push_back(x.verts[v]); v = a.first->second; } auto a = nm.emplace(t.mat, (int)m.mats.size()); if (a.second) m.mats.push_back(x.mats[t.mat]); q.mat = a.first->second; m.tris.push_back(q); } }
    std::string why; const Bytes w = write_model(m, &why); if (w.empty()) { fprintf(stderr, "[person] %s\n", why.c_str()); return h; }
    const uint32_t a = room(w.size()); if (!a) { s_rest = 4; return h; }
    put(a, w); const CPU keep = *c; c->r[3] = a; G.fix(c); *c = keep;
    return out = a;
}
}  // namespace person
