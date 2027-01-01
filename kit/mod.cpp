#include "mod.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <set>
#include <sstream>

#include "third/stb/stb_image.h"

namespace lk2 {
static bool fail(std::string* w, const std::string& s) { if (w) *w = s; return false; }

const std::vector<Field>& fields(int game) {
    static const std::vector<Field> one{
        {"power1", "Attack 1 power", "", 0x0C, 4, 0, 9999}, {"power2", "Attack 2 power", "", 0x2C, 4, 0, 9999},
        {"hp", "HP", "", 0x64, 4, 1, 9999}, {"defence", "Defence", "", 0x68, 4, 0, 999}, {"element", "Element", "", 0x61, 1, 0, 4}};
    static const std::vector<Field> two{
        {"power1", "Attack 1 power", "", R_ATK1, 4, 0, 9999}, {"power2", "Attack 2 power", "", R_ATK2, 4, 0, 9999},
        {"hp", "HP", "", R_HP, 4, 1, 9999}, {"defence", "Defence", "", R_DEF, 4, 0, 999}, {"cost", "Stones to use it", "", R_COST, 1, 0, 99}, {"life", "Lifespan", "The game shows this as HP x lifespan / 30.", 0xDE, 2, 0, 9999}, {"element", "Element", "", R_ELEMENT, 1, 0, 5}};
    return game == 1 ? one : two;
}

// ---- Zip, stored on writing; stored or deflated on reading
static uint32_t crc(const uint8_t* p, size_t n) {
    static uint32_t t[256]; if (!t[1]) for (uint32_t i = 0; i < 256; i++) { uint32_t c = i; for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ c >> 1 : c >> 1; t[i] = c; }
    uint32_t c = ~0u; while (n--) c = t[(c ^ *p++) & 255] ^ c >> 8; return ~c;
}
static void l16(Bytes& b, uint32_t v) { b.push_back((uint8_t)v); b.push_back((uint8_t)(v >> 8)); }
static void l32(Bytes& b, uint32_t v) { l16(b, v & 0xFFFF); l16(b, v >> 16); }
static uint32_t g16(const uint8_t* p) { return p[0] | p[1] << 8; }
static uint32_t g32(const uint8_t* p) { return g16(p) | g16(p + 2) << 16; }
static Bytes zip(const std::vector<std::pair<std::string, Bytes>>& f) {
    Bytes o, dir;
    for (auto& [n, d] : f) {
        const uint32_t at = (uint32_t)o.size(), c = crc(d.data(), d.size());
        auto head = [&](Bytes& b) { l16(b, 20); l16(b, 0x800); l16(b, 0); l16(b, 0); l16(b, 0x5C21); l32(b, c); l32(b, (uint32_t)d.size()); l32(b, (uint32_t)d.size()); l16(b, (uint32_t)n.size()); l16(b, 0); };
        l32(o, 0x04034B50); head(o); o.insert(o.end(), n.begin(), n.end()); o.insert(o.end(), d.begin(), d.end());
        l32(dir, 0x02014B50); l16(dir, 20); head(dir); l16(dir, 0); l16(dir, 0); l16(dir, 0); l32(dir, 0); l32(dir, at); dir.insert(dir.end(), n.begin(), n.end());
    }
    const uint32_t at = (uint32_t)o.size(); o.insert(o.end(), dir.begin(), dir.end());
    l32(o, 0x06054B50); l16(o, 0); l16(o, 0); l16(o, (uint32_t)f.size()); l16(o, (uint32_t)f.size()); l32(o, (uint32_t)dir.size()); l32(o, at); l16(o, 0);
    return o;
}
static bool unzip(const Bytes& b, std::map<std::string, Bytes>* out) {
    if (b.size() < 22) return false;
    size_t e = b.size() - 22; while (g32(&b[e]) != 0x06054B50) { if (!e || b.size() - e > 70000) return false; e--; }
    const uint32_t n = g16(&b[e + 10]); size_t p = g32(&b[e + 16]);
    for (uint32_t i = 0; i < n; i++) {
        if (p + 46 > b.size() || g32(&b[p]) != 0x02014B50) return false;
        const uint32_t how = g16(&b[p + 10]), pk = g32(&b[p + 20]), un = g32(&b[p + 24]), nl = g16(&b[p + 28]), ex = g16(&b[p + 30]) + g16(&b[p + 32]), at = g32(&b[p + 42]);
        if (p + 46 + nl > b.size() || (uint64_t)at + 30 > b.size() || un > 64u << 20) return false;
        const std::string name((const char*)&b[p + 46], nl); p += 46 + nl + ex;
        const size_t d = (size_t)at + 30 + g16(&b[at + 26]) + g16(&b[at + 28]); if (d + pk > b.size()) return false;
        if (how == 0) (*out)[name].assign(b.begin() + d, b.begin() + d + pk);
        else if (how == 8) { int got = 0; char* q = stbi_zlib_decode_noheader_malloc((const char*)&b[d], (int)pk, &got); if (!q) return false; (*out)[name].assign(q, q + got); free(q); }
        else return false;
    }
    return true;
}

// ---- The maker's own model, as it was imported
struct Out { Bytes b; void u(uint32_t v) { l32(b, v); } void f(float v) { uint32_t x; memcpy(&x, &v, 4); l32(b, x); } void v(V3 p) { f(p.x); f(p.y); f(p.z); } void s(const std::string& t) { u((uint32_t)t.size()); b.insert(b.end(), t.begin(), t.end()); } };
struct In { const Bytes& b; size_t p = 0; bool ok = true; uint32_t u() { if (p + 4 > b.size()) { ok = false; return 0; } p += 4; return g32(&b[p - 4]); } float f() { const uint32_t x = u(); float v; memcpy(&v, &x, 4); return std::isfinite(v) ? v : 0; }
    V3 v() { V3 r; r.x = f(); r.y = f(); r.z = f(); return r; } std::string s() { const uint32_t n = u(); if (n > 4096 || p + n > b.size()) { ok = false; return ""; } p += n; return std::string((const char*)&b[p - n], n); }
    uint32_t n(uint32_t each) { const uint32_t k = u(); if ((uint64_t)k * each > b.size() - std::min(p, b.size())) { ok = false; return 0; } return k; } };
static Bytes pack_source(const Source& s) {
    Out o; o.u(1); o.u((uint32_t)s.bones.size()); for (auto& q : s.bones) { o.s(q.name); o.u((uint32_t)q.parent); o.v(q.pos); }
    o.u((uint32_t)s.verts.size()); for (auto& q : s.verts) { o.v(q.p); o.v(q.n); o.f(q.u); o.f(q.v); o.u(q.colour); for (int i = 0; i < 4; i++) { o.u((uint32_t)q.bone[i]); o.f(q.w[i]); } }
    o.u((uint32_t)s.tris.size()); for (auto& q : s.tris) { for (int k : q.v) o.u((uint32_t)k); o.u((uint32_t)q.mat); }
    o.u((uint32_t)s.mats.size()); for (auto& q : s.mats) { o.s(q.name); o.u((uint32_t)q.image); o.u((q.two_sided ? 1u : 0u) | (q.see_through ? 2u : 0u)); for (float c : q.rgba) o.f(c); }
    o.u((uint32_t)s.role.size()); for (int r : s.role) o.u((uint32_t)r);
    return o.b;
}
static bool unpack_source(const Bytes& b, Source* s) {
    In i{b}; if (i.u() != 1) return false;
    s->bones.resize(i.n(20)); for (auto& q : s->bones) { q.name = i.s(); q.parent = (int)i.u(); q.pos = i.v(); }
    s->verts.resize(i.n(68)); for (auto& q : s->verts) { q.p = i.v(); q.n = i.v(); q.u = i.f(); q.v = i.f(); q.colour = i.u(); for (int k = 0; k < 4; k++) { q.bone[k] = (int)i.u(); q.w[k] = i.f(); } }
    s->tris.resize(i.n(16)); for (auto& q : s->tris) { for (int& k : q.v) k = (int)i.u(); q.mat = (int)i.u(); }
    s->mats.resize(i.n(28)); for (auto& q : s->mats) { q.name = i.s(); q.image = (int)i.u(); const uint32_t f = i.u(); q.two_sided = f & 1; q.see_through = f & 2; for (float& c : q.rgba) c = i.f(); }
    s->role.resize(i.n(4)); for (int& r : s->role) r = (int)i.u();
    if (!i.ok) return false;
    const int nb = (int)s->bones.size(), nv = (int)s->verts.size(), nm = (int)s->mats.size();
    for (int k = 0; k < nb; k++) if (s->bones[k].parent < -1 || s->bones[k].parent >= nb || s->bones[k].parent == k) return false;
    for (int k = 0; k < nb; k++) { int p = k, g = 0; while (p >= 0 && g++ <= nb) p = s->bones[p].parent; if (g > nb) return false; }
    for (auto& q : s->verts) for (int& k : q.bone) if (k < -1 || k >= nb) return false;
    for (auto& q : s->tris) { for (int k : q.v) if (k < 0 || k >= nv) return false; if (q.mat < 0 || q.mat >= std::max(nm, 1)) return false; }
    for (int& r : s->role) if (r < -1 || r >= nb) return false;
    return s->role.empty() || s->role.size() == ROLES;
}

static std::string esc(const std::string& s) { std::string o; for (char c : s) if (c == '\n') o += "\\n"; else if (c == '\\') o += "\\\\"; else if (c != '\r') o += c; return o; }
static std::string unesc(const std::string& s) { std::string o; for (size_t i = 0; i < s.size(); i++) if (s[i] == '\\' && i + 1 < s.size()) { i++; o += s[i] == 'n' ? '\n' : s[i]; } else o += s[i]; return o; }

bool save_mod(const Mod& m, const std::string& path, std::string* why) {
    std::ostringstream o;
    o << "format=1\ngame=" << m.game << "\nkind=" << (m.character ? "character" : "card") << "\nuid=" << m.uid << "\nname=" << esc(m.name) << "\nauthor=" << esc(m.author) << "\nabout=" << esc(m.about) << "\n";
    for (int i = 0; i < 3; i++) if (!m.attack[i].empty()) o << "attack" << i + 1 << "=" << esc(m.attack[i]) << "\n";
    o << "donor=" << m.donor << "\nrig=" << m.rig << "\nmesh=" << m.mesh << "\ncopies=" << m.copies << "\nframe=" << m.frame << "\nart_from=" << m.art_from << "\n";
    const Fit& f = m.fit; o << "size=" << f.size << "\nthick=" << f.thick << "\nmove=" << f.move.x << " " << f.move.y << " " << f.move.z << "\nyaw=" << f.yaw << "\nown_shape=" << f.own_shape << "\nbind=" << f.bind << "\n";
    for (auto& [i, e] : m.mats) if (!(e == MatEdit{})) o << "material=" << i << " " << e.image << " " << e.sides << " " << e.wrap << " " << e.tint[0] << " " << e.tint[1] << " " << e.tint[2] << " " << e.cut << " " << e.shine << " " << e.sharp << " " << e.reflect << " " << e.scale[0] << " " << e.scale[1] << " " << e.move[0] << " " << e.move[1] << "\n";
    for (auto& [i, v] : m.moves) o << "anim=" << i << " " << v.set << " " << v.clip << " " << v.number << " " << v.seconds << " " << v.begin << " " << v.end << " " << v.travel << " " << v.yaw << " " << v.from << "\n";
    for (auto& [n, v] : m.events) { o << "events=" << n << "\n"; for (auto& e : v) { o << "event=" << n << " " << e.fx; for (int k : e.w) o << " " << k; o << "\n"; } }
    for (size_t i = 0; i < m.fx.size(); i++) { const FxEdit& e = m.fx[i]; o << "fx=" << e.base << " " << e.size << " " << e.time << " " << e.speed << " " << e.tint[0] << " " << e.tint[1] << " " << e.tint[2] << " " << esc(e.name) << "\n"; for (auto& [k, v] : e.v) o << "fx.set=" << k << " " << v << "\n"; for (auto& [k, v] : e.own) o << "fx.picture=" << k << " " << v << "\n"; }
    for (auto& p : m.fxpics) o << "fxpic=" << p.across << " " << p.down << "\n";
    if (m.mapped) { o << "map="; for (int q : f.map) o << q << " "; o << "\n"; }
    for (auto& [k, v] : m.stat) o << "stat." << k << "=" << v << "\n";
    const std::string t = o.str(); std::vector<std::pair<std::string, Bytes>> z{{"mod.txt", Bytes(t.begin(), t.end())}};
    if (m.art.ok()) z.push_back({"art.png", png(m.art)});
    if (m.mesh == "own") { z.push_back({"model.bin", pack_source(m.own)}); for (size_t i = 0; i < m.own.images.size(); i++) if (!m.paint.count((int)i)) z.push_back({"texture" + std::to_string(i) + ".png", png(m.own.images[i])}); }
    for (size_t i = 0; i < m.fxpics.size(); i++) if (m.fxpics[i].im.ok()) z.push_back({"effect" + std::to_string(i) + ".png", png(m.fxpics[i].im)});
    for (size_t i = 0; i < m.clips.size(); i++) z.push_back({"clips" + std::to_string(i) + ".bin", pack_clips(m.clips[i])});
    for (auto& [i, im] : m.paint) z.push_back({"texture" + std::to_string(i) + ".png", png(im)});
    return spit(path, zip(z)) || fail(why, "The file couldn't be written.");
}
bool load_mod(const std::string& path, Mod* m, std::string* why) {
    *m = {}; std::map<std::string, Bytes> z; const Bytes b = slurp(path);
    if (b.empty() || !unzip(b, &z) || !z.count("mod.txt")) return fail(why, "This isn't a card or character file, or it's damaged.");
    std::istringstream i(std::string(z["mod.txt"].begin(), z["mod.txt"].end())); std::string l; int format = 0;
    while (std::getline(i, l)) {
        if (!l.empty() && l.back() == '\r') l.pop_back();
        const size_t q = l.find('='); if (q == std::string::npos) continue; const std::string k = l.substr(0, q), v = l.substr(q + 1); const int n = atoi(v.c_str()); const float r = (float)atof(v.c_str());
        if (k == "format") format = n; else if (k == "game") m->game = n; else if (k == "kind") m->character = v == "character"; else if (k == "uid") m->uid = v; else if (k == "name") m->name = unesc(v);
        else if (k == "author") m->author = unesc(v); else if (k == "about") m->about = unesc(v); else if (k == "attack1") m->attack[0] = unesc(v); else if (k == "attack2") m->attack[1] = unesc(v); else if (k == "attack3") m->attack[2] = unesc(v);
        else if (k == "donor") m->donor = n; else if (k == "rig") m->rig = v; else if (k == "mesh") m->mesh = v; else if (k == "copies") m->copies = std::clamp(n, 0, 30); else if (k == "frame") m->frame = n; else if (k == "art_from") m->art_from = n;
        else if (k == "size") m->fit.size = r; else if (k == "thick") m->fit.thick = r; else if (k == "move") sscanf(v.c_str(), "%f %f %f", &m->fit.move.x, &m->fit.move.y, &m->fit.move.z); else if (k == "yaw") m->fit.yaw = r; else if (k == "own_shape") m->fit.own_shape = n; else if (k == "bind") m->fit.bind = n;
        else if (k == "map") { std::istringstream s(v); int x; while (s >> x) m->fit.map.push_back(x); m->mapped = true; }
        else if (k == "material") { MatEdit e; int i; if (sscanf(v.c_str(), "%d %d %d %d %f %f %f %f %f %f %f %f %f %f %f", &i, &e.image, &e.sides, &e.wrap, &e.tint[0], &e.tint[1], &e.tint[2], &e.cut, &e.shine, &e.sharp, &e.reflect, &e.scale[0], &e.scale[1], &e.move[0], &e.move[1]) == 15) { e.wrap = std::clamp(e.wrap, -1, 2); m->mats[i] = e; } }
        else if (k == "events") m->events[n];
        else if (k == "event") { std::istringstream q(v); int a = 0, x; Event e; q >> a >> e.fx; for (int16_t& w : e.w) if (q >> x) w = (int16_t)x; if (q || q.eof()) m->events[a].push_back(e); }
        else if (k == "fx") { FxEdit e; int c = 0; if (sscanf(v.c_str(), "%d %f %f %f %f %f %f %n", &e.base, &e.size, &e.time, &e.speed, &e.tint[0], &e.tint[1], &e.tint[2], &c) >= 7) { if (c > 0 && c <= (int)v.size()) e.name = unesc(v.substr(c)); e.size = std::clamp(e.size, .01f, 100.f); e.time = std::clamp(e.time, .05f, 20.f); m->fx.push_back(e); } }
        else if (k == "fx.set" && !m->fx.empty()) { const size_t g = v.find(' '); if (g != std::string::npos) m->fx.back().v[v.substr(0, g)] = (float)atof(v.c_str() + g); }
        else if (k == "fx.picture" && !m->fx.empty()) { int a, b; if (sscanf(v.c_str(), "%d %d", &a, &b) == 2) m->fx.back().own[a] = b; }
        else if (k == "fxpic") { FxPicture p; sscanf(v.c_str(), "%d %d", &p.across, &p.down); p.across = std::clamp(p.across, 1, 16); p.down = std::clamp(p.down, 1, 16); m->fxpics.push_back(p); }
        else if (k == "anim") { Move e; int i, c = 0; if (sscanf(v.c_str(), "%d %d %d %d %f %f %f %d %f %n", &i, &e.set, &e.clip, &e.number, &e.seconds, &e.begin, &e.end, &e.travel, &e.yaw, &c) == 9) { if (c > 0 && c <= (int)v.size()) e.from = v.substr(c); m->moves[i] = e; } }
        else if (k.rfind("stat.", 0) == 0) m->stat[k.substr(5)] = n;
    }
    if (format != 1) return fail(why, "This file is from a newer version of the creator.");
    if ((m->game != 1 && m->game != 2) || m->uid.empty()) return fail(why, "This file is damaged.");
    if (z.count("art.png")) load_image(z["art.png"].data(), z["art.png"].size(), &m->art);
    int images = 0;
    if (m->mesh == "own") { if (!unpack_source(z["model.bin"], &m->own)) return fail(why, "The model in this file is damaged."); for (auto& q : m->own.mats) images = std::max(images, q.image + 1); images = std::min(images, 64); m->own.images.resize(images); }
    for (auto& [n, d] : z) { int k; if (sscanf(n.c_str(), "texture%d.png", &k) == 1 && k >= 0 && k < 64) { Image im; if (!load_image(d.data(), d.size(), &im)) continue; if (m->mesh == "own") { if (k < images) m->own.images[k] = im; } else m->paint[k] = im; } }
    for (size_t i = 0; i < m->fxpics.size(); i++) { const Bytes& q = z["effect" + std::to_string(i) + ".png"]; if (!q.empty()) load_image(q.data(), q.size(), &m->fxpics[i].im); }
    for (auto& [a, v] : m->events) for (Event& e : v) if (e.fx >= (int)m->fx.size()) e.fx = -1;
    for (int i = 0; i < 200 && z.count("clips" + std::to_string(i) + ".bin"); i++) { ClipSet c; if (!unpack_clips(z["clips" + std::to_string(i) + ".bin"], &c)) return fail(why, "An animation in this file is damaged."); m->clips.push_back(std::move(c)); }
    m->from = path;
    return true;
}
std::vector<Mod> load_folder(const std::string& folder, int game, std::vector<std::string>* notes) {
    std::vector<Mod> r; std::error_code ec; std::vector<std::string> f;
    for (auto it = std::filesystem::directory_iterator(folder, ec); !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
        std::string e = it->path().extension().string(); for (char& c : e) if (c >= 'A' && c <= 'Z') c += 32; if (e == ".lkcard" || e == ".lkchar") f.push_back(it->path().string());
    }
    std::sort(f.begin(), f.end()); std::set<std::string> seen;
    for (auto& p : f) {
        Mod m; std::string why; const std::string leaf = std::filesystem::path(p).filename().string();
        if (!load_mod(p, &m, &why)) { if (notes) notes->push_back(leaf + ": " + why); continue; }
        if (m.game != game) { if (notes) notes->push_back(leaf + ": it's for the other game."); continue; }
        if (!seen.insert(m.uid).second) { if (notes) notes->push_back(leaf + ": a copy of one that's already here."); continue; }
        r.push_back(std::move(m));
    }
    return r;
}

// ---- What the games are given
std::vector<int> free_slots(int game) {
    std::vector<int> r = game == 1 ? std::vector<int>{6, 7, 8, 9, 14, 17, 19, 26, 29, 30, 37, 52, 60} : std::vector<int>{184, 186, 187, 194, 203, 208, 220};
    // Past the cards; the ones left out are bosses and combined attacks, which have records or sounds of their own.
    static const std::set<int> taken{240, 241, 242, 243, 244, 245, 246, 252, 253, 256, 257, 258, 269, 270, 271, 272, 273, 274, 275, 286, 288};
    if (game == 2) for (int i = 233; i <= 298; i++) if (!taken.count(i)) r.push_back(i);
    return r;
}
std::string card_file(int game, int n, bool versus) { char s[64]; (void)game; snprintf(s, sizeof s, versus ? "game/ctm2/e%03dc.CTM" : "game/ctm/e%03d.CTM", n); return s; }
std::string katia_rig() { return "katia"; }
bool read_rig(const ReadFile& read, const std::string& path, Creature* out, std::string* why) {
    Bytes b;
    if (path == katia_rig()) {
        Pack a, p; Bytes t; if (!read("game/rune.pdg", &b) || !read("game/c001.TEX", &t) || !read_pack(b, 0, &a) || a.at.empty() || !read_pack(a.bytes, a.at[0], &p) || p.at.empty()) return fail(why, "Katia's files can't be read from the disc.");
        if (!read_body(Bytes(p.bytes.begin() + p.at[0], p.bytes.begin() + p.at[0] + p.size[0]), out, why)) return false;
        Pack x; if (read_pack(t, 0, &x)) for (size_t i = 0; i < x.at.size(); i++) { Texture q; if (x.at[i] && read_gtx(&x.bytes[x.at[i]], x.bytes.size() - x.at[i], &q)) out->tex.push_back(q); }
        out->file.assign(p.bytes.begin() + p.at[0], p.bytes.begin() + p.at[0] + p.size[0]); return true;
    }
    if (path.rfind("game/", 0) != 0 || path.find("..") != std::string::npos || !read(path, &b)) return fail(why, "The disc has no file " + path + ".");
    return read_creature(b, out, why);
}
static float rdf(const uint8_t* p) { const uint32_t v = rd32(p); float f; memcpy(&f, &v, 4); return f; }
static void wrf(uint8_t* p, float f) { uint32_t v; memcpy(&v, &f, 4); wr32(p, v); }
// What polished things mirror: a bright sky with a window of light in it, a horizon, a dark ground.
Image surroundings(float amount) {
    Image im; im.w = im.h = 64; im.rgba.resize(64 * 64 * 4);
    for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) {
        const float v = 1 - y / 63.f, u = x / 63.f, sky = std::clamp((v - .48f) * 12, 0.f, 1.f), lit = std::exp(-((u - .36f) * (u - .36f) * 30 + (v - .74f) * (v - .74f) * 60));
        const float a[3] = {.16f + .1f * v, .14f + .1f * v, .13f + .1f * v}, b[3] = {.42f + .2f * v, .5f + .2f * v, .62f + .2f * v};
        for (int j = 0; j < 3; j++) im.rgba[(y * 64 + x) * 4 + j] = (uint8_t)std::clamp(((a[j] + (b[j] - a[j]) * sky) + lit * .6f) * amount * 255, 0.f, 255.f); im.rgba[(y * 64 + x) * 4 + 3] = 255;
    }
    return im;
}
MatEdit mat_now(const Mod& m, const Source& s, const Model& b, int i) {
    MatEdit e; if (auto it = m.mats.find(i); it != m.mats.end()) e = it->second; if (i >= (int)b.mats.size()) return e; const Material& t = b.mats[i]; const bool one = b.game == 1; const int f = one ? 12 : 28;
    if (e.image == -2) e.image = i < (int)s.mats.size() ? s.mats[i].image : -1; if (e.sides < 0) e.sides = t.two_sided; if (e.wrap < 0) e.wrap = t.wrap; if (e.tint[0] < 0) for (int j = 0; j < 3; j++) { e.tint[j] = 1; if (e.image < 0) e.tint[j] = i < (int)s.mats.size() && s.mats[i].image < 0 ? s.mats[i].rgba[j] : .78f; } if (e.cut < 0) e.cut = .5f;
    const bool on = one || t.raw[0] & 1; if (e.shine < 0) e.shine = on ? rdf(t.raw + f) : 0; if (e.sharp < 0) e.sharp = on && rdf(t.raw + f + 4) > 0 ? rdf(t.raw + f + 4) : 16; if (e.reflect < 0) e.reflect = 0;
    return e;
}
static Bytes part(const Pack& p, size_t i) { return i < p.at.size() && p.at[i] ? Bytes(p.bytes.begin() + p.at[i], p.bytes.begin() + p.at[i] + p.size[i]) : Bytes{}; }
static std::string plain_name(std::string s) { const size_t c = s.find_last_of(":|"); if (c != std::string::npos) s = s.substr(c + 1); for (char& q : s) if (q >= 'A' && q <= 'Z') q += 32; return s; }
Timeline timeline_of(const Creature& c) { Timeline t; Pack all, body; if (read_pack(c.file, 0, &all) && all.at.size() > 1 && read_pack(c.file, all.at[1], &body)) read_timeline(part(body, 2), &t); return t; }
void stretch_events(std::vector<Event>* v, float by) { for (Event& e : *v) { e.w[2] = (int16_t)std::lround(e.w[2] * by); if (e.w[3] > 0) e.w[3] = (int16_t)std::max(1L, std::lround(e.w[3] * by)); } }
bool rework(const Mod& m, const ReadFile& read, Creature* rig, std::string* why, const std::vector<int>* fx) {
    if (m.moves.empty() && m.events.empty()) return true;
    Pack all, body; if (!read_pack(rig->file, 0, &all) || all.at.size() < 2 || !read_pack(rig->file, all.at[1], &body)) return fail(why, "The animations of the card it acts like can't be read.");
    std::vector<Bytes> p; for (size_t i = 0; i < body.at.size(); i++) p.push_back(part(body, i)); std::map<std::string, Creature> theirs; Timeline line; const bool lined = p.size() > 2 && read_timeline(p[2], &line);
    for (auto& [n, v] : m.moves) for (Anim& a : rig->anims) if (a.number == n && n < (int)p.size()) {
        const float was = a.frames;
        if (!v.from.empty()) {
            auto it = theirs.find(v.from); if (it == theirs.end()) { Creature c; if (!read_rig(read, v.from, &c, why)) continue; it = theirs.emplace(v.from, std::move(c)).first; } const Creature& c = it->second;
            const Anim* by = nullptr; for (auto& q : c.anims) if (q.number == v.number) by = &q; if (!by) continue;
            if (same_bones(c.model, rig->model) && by->tracks.size() == a.tracks.size()) a = stretch(a, *by, v); else a = retarget(*rig, a, clips_of(c, v.number), 0, {}, v);
        } else if (v.set >= 0 && v.set < (int)m.clips.size() && v.clip >= 0 && v.clip < (int)m.clips[v.set].clips.size()) {
            const ClipSet& s = m.clips[v.set]; std::vector<int> map;   // the same bones as the maker's model has: matched in the same way
            if (m.mesh == "own" && m.fit.map.size() == m.own.bones.size()) { std::map<std::string, int> by; int want = 0, got = 0; for (size_t i = 0; i < m.own.bones.size(); i++) if (m.fit.map[i] >= 0) { by[plain_name(m.own.bones[i].name)] = m.fit.map[i]; want++; } map.assign(s.bones.size(), -1); for (size_t i = 0; i < s.bones.size(); i++) { auto q = by.find(plain_name(s.bones[i].name)); if (q != by.end()) { map[i] = q->second; got++; } } if (!want || got < want * .6f) map.clear(); }
            a = retarget(*rig, a, s, v.clip, map, v);
        } else continue;
        p[n] = write_anim(a, p[n]); if (auto l = line.at.find(n); l != line.at.end() && a.frames != was && !m.events.count(n)) stretch_events(&l->second, a.frames / std::max(was, 1.f));
    }
    for (auto& [n, v] : m.events) { auto& to = line.at[n] = v; for (size_t i = to.size(); i--;) { Event& e = to[i]; if (e.kind() == EV_FX && e.fx >= 0) { if (fx && e.fx < (int)fx->size() && (*fx)[e.fx] >= 0) e.w[11] = (int16_t)(*fx)[e.fx]; else { to.erase(to.begin() + i); continue; } } const int joints_ = rig->anims.empty() ? 1 : (int)rig->anims[0].tracks.size(); if (e.w[4] < 0 || e.w[4] >= joints_) e.w[4] = 0; if (e.kind() < 1 || e.kind() > (m.game == 1 ? 3 : 4) || (e.kind() == EV_FX && e.fx < 0 && (e.w[11] < 0 || e.w[11] > (m.game == 1 ? 255 : 1022)))) to.erase(to.begin() + i); } }
    if (lined) p[2] = write_timeline(line);
    const Bytes b = make_pack(p); Bytes f(rig->file.begin(), rig->file.begin() + all.at[1]); f.insert(f.end(), b.begin(), b.end()); while (f.size() & 31) f.push_back(0); wr32(&f[0], (uint32_t)f.size()); rig->file = f;
    return true;
}
static int power2(int n, int most) { int p = 8; while (p < n && p < most) p *= 2; return p; }
bool build(const Mod& m, const ReadFile& read, const Creature& rig, uint16_t first, Model* model, std::vector<Texture>* tex, std::string* why) {
    tex->clear();
    Creature game; Source src; const Source* s = &m.own; const bool same = m.mesh.empty();
    if (m.mesh != "own") { if (!same && !read_rig(read, m.mesh, &game, why)) return false; src = from_creature(same ? rig : game); s = &src; }
    if (s->verts.empty() || s->tris.empty()) return fail(why, "There's no model in it.");
    if (same) *model = rig.model;
    else { Fit f = m.fit; if (!m.mapped || f.map.size() != s->bones.size()) f.map = auto_map(*s, rig); *model = fit(*s, rig, f); }
    // Textures: one for each picture as it's used, and a flat one for each plain colour.
    std::map<std::string, int> at;
    const std::vector<Material> theirs = same ? rig.model.mats : m.mesh != "own" ? game.model.mats : std::vector<Material>{};
    const std::vector<Texture>& ttex = same ? rig.tex : game.tex; const bool one = model->game == 1;
    // Characters have room of their own, past the console's memory; cards share the console's with everything else.
    int most = m.character ? 1024 : 256; for (; most > 256; most /= 2) { size_t sum = 0; for (const Image& im : s->images) sum += (size_t)power2(im.w, most) * power2(im.h, most) * 2 / 3; if (sum < 2500000) break; }
    for (size_t i = 0; i < model->mats.size(); i++) {
        const SrcMat q = i < s->mats.size() ? s->mats[i] : SrcMat{}; const auto ed = m.mats.find((int)i); const MatEdit e = ed == m.mats.end() ? MatEdit{} : ed->second;
        if (e.scale[0] != 1 || e.scale[1] != 1 || e.move[0] != 0 || e.move[1] != 0) {
            std::map<int, int> own; for (Triangle& t : model->tris) if (t.mat == (int)i) for (int& v : t.v) { auto a = own.emplace(v, (int)model->verts.size()); if (a.second) { Vertex w = model->verts[v]; w.u = w.u * e.scale[0] + e.move[0]; w.v = w.v * e.scale[1] + e.move[1]; model->verts.push_back(w); } v = a.first->second; }
        }
        float lo = 0, hi = 0; for (const Triangle& t : model->tris) if (t.mat == (int)i) for (int v : t.v) { lo = std::min({lo, model->verts[v].u, model->verts[v].v}); hi = std::max({hi, model->verts[v].u, model->verts[v].v}); }
        const int pic = e.image == -2 ? q.image : e.image; const Texture* keep = nullptr; int k; bool holes = false;
        const bool plain = !(pic >= 0 && pic < (int)s->images.size() && s->images[pic].ok()), tinted = e.tint[0] >= 0 && (plain || e.tint[0] != 1 || e.tint[1] != 1 || e.tint[2] != 1); auto shade = [&](Image& im) { if (tinted && !plain) for (size_t a = 0; a + 3 < im.rgba.size(); a += 4) for (int j = 0; j < 3; j++) im.rgba[a + j] = (uint8_t)std::clamp(im.rgba[a + j] * e.tint[j] + .5f, 0.f, 255.f); };
        auto add = [&](const std::string& key, auto&& make) { auto it = at.find(key); if (it == at.end()) { it = at.emplace(key, (int)tex->size()).first; tex->push_back(make((uint16_t)(first + tex->size()))); } return it->second; };
        char key[160];
        if (!plain) {
            const auto p = m.paint.find(pic); const int wrap = e.wrap >= 0 ? e.wrap : lo < -.02f || hi > 1.02f ? 1 : 0;
            if (p == m.paint.end() && e.image == -2 && !tinted && e.cut < 0 && i < theirs.size()) for (const Texture& t : ttex) if (t.id == theirs[i].tex) keep = &t;
            const Image& from = p != m.paint.end() ? p->second : s->images[pic];
            if (keep) { snprintf(key, sizeof key, "game %d %d", keep->id, e.wrap); k = add(key, [&](uint16_t id) { Texture t = *keep; t.id = id; wr16(&t.raw[8], id); if (e.wrap >= 0) t.raw[20] = (uint8_t)((t.raw[20] & 15) | e.wrap << 6 | e.wrap << 4); return t; }); }
            else { snprintf(key, sizeof key, "picture %d %d %.3f %.3f %.3f %.3f", pic, wrap, e.tint[0], e.tint[1], e.tint[2], e.cut); k = add(key, [&](uint16_t id) {
                Image im = resize(from, power2(from.w, most), power2(from.h, most)); shade(im); if (e.cut >= 0) for (size_t a = 3; a < im.rgba.size(); a += 4) im.rgba[a] = im.rgba[a] >= e.cut * 255 ? 255 : 0; return encode(id, im, GX_CMPR, 3, wrap); }); }
            const int lim = e.cut < 0 ? 128 : std::max(0, (int)std::ceil(e.cut * 255)); for (size_t a = 3; a < from.rgba.size() && !holes; a += 4) holes = from.rgba[a] < lim;
        } else {
            uint8_t c[4]; for (int j = 0; j < 4; j++) c[j] = (uint8_t)std::clamp(q.rgba[j] * 255 + .5f, 0.f, 255.f); if (q.image >= 0) c[0] = c[1] = c[2] = 200; if (tinted) for (int j = 0; j < 3; j++) c[j] = (uint8_t)std::clamp(e.tint[j] * 255 + .5f, 0.f, 255.f);
            Image im; im.w = im.h = 32; im.rgba.resize(4096); for (int j = 0; j < 1024; j++) { memcpy(&im.rgba[j * 4], c, 3); im.rgba[j * 4 + 3] = 255; }
            snprintf(key, sizeof key, "plain %02X%02X%02X", im.rgba[0], im.rgba[1], im.rgba[2]); k = add(key, [&](uint16_t id) { return encode(id, im, GX_CMPR, 1); });
        }
        const uint16_t id = (*tex)[k].id; Material& t = model->mats[i];
        const bool both = e.sides >= 0 ? e.sides != 0 : i < theirs.size() ? theirs[i].two_sided : q.two_sided || holes;
        t = i < theirs.size() ? theirs[i] : plain_material(model->game, id, both); t.tex = id; wr16(t.raw + (one ? 4 : 12), id); if (i < theirs.size() && one) t.raw[0] |= 0x40;
        t.two_sided = both; const uint8_t side = one ? 0x80 : 2; t.raw[0] = (uint8_t)((t.raw[0] & ~side) | (both ? side : 0));
        const int f = one ? 12 : 28; if (e.sharp >= 0) wrf(t.raw + f + 4, std::max(e.sharp, .1f));
        if (e.shine >= 0) { wrf(t.raw + f, e.shine); if (!one) t.raw[0] = (uint8_t)((t.raw[0] & ~1) | (e.shine > 0)); else if (e.shine <= 0) wrf(t.raw + f + 4, 0); }
        if (e.shine > 0 && rdf(t.raw + f + 4) <= 0) wrf(t.raw + f + 4, 16);
        t.shiny = e.shine >= 0 ? e.shine > 0 : t.shiny; t.shine = t.shiny ? rdf(t.raw + f) : 0; t.sharp = t.shiny ? rdf(t.raw + f + 4) : 0; t.wrap = (*tex)[k].raw[20] >> 6 & 3; t.reflect = std::max(0.f, one ? 0.f : e.reflect);
        if (!one && e.reflect >= 0) {   // a second layer, looked up by which way the surface faces
            t.raw[0] = (uint8_t)((t.raw[0] & 31) | (e.reflect > 0 ? 32 : 0)); t.raw[5] = e.reflect > 0 ? 0x80 : 0; uint16_t r = 0xFFFF;
            if (e.reflect > 0) { snprintf(key, sizeof key, "around %.3f", e.reflect); r = (*tex)[add(key, [&](uint16_t id) { return encode(id, surroundings(e.reflect), GX_RGB5A3, 1); })].id; } wr16(t.raw + 14, r);
        }
    }
    return true;
}

static const char* card_pack(int game) { return game == 1 ? "game/card.tex" : "game/menu/card.tex"; }
static bool card_records(int game, const ReadFile& read, std::vector<Bytes>* out) {
    Bytes b;
    if (game == 2) { Tables t; if (!read("game/rune.pdm", &b) || !read_tables(b, &t)) return false; *out = t.cards; return true; }
    Pack p; if (!read("game/Menu.CRD", &b) || !read_pack(b, 0, &p)) return false; out->assign(p.at.size(), {});
    for (size_t i = 0; i < p.at.size(); i++) if (p.at[i]) (*out)[i].assign(p.bytes.begin() + p.at[i], p.bytes.begin() + p.at[i] + p.size[i]); return true;
}
static const int kElement[3] = {0, 0x61, R_ELEMENT};
Image card_frame(int game, const ReadFile& read, int element) {
    Bytes b; Pack p; std::vector<Bytes> rec; Image o;
    if (!read(card_pack(game), &b) || !read_pack(b, 0, &p) || !card_records(game, read, &rec)) return o;
    std::vector<Image> im; for (size_t i = 1; i < rec.size() && im.size() < 24; i++) if ((int)rec[i].size() > kElement[game] && rec[i][kElement[game]] == element) {
        for (size_t k = 0; k < p.at.size(); k++) { Texture t; if (p.at[k] && rd16(&p.bytes[p.at[k] + 8]) == 0x1388 + i && read_gtx(&p.bytes[p.at[k]], p.bytes.size() - p.at[k], &t) && t.w > 60) { im.push_back(decode(t)); break; } }
    }
    if (im.size() < 4) return o;
    // What the pictures of one element have in common is the frame.
    o.w = im[0].w; o.h = im[0].h; o.rgba.resize(im[0].rgba.size()); const size_t n = im.size();
    std::vector<float> dev((size_t)o.w * o.h);
    for (size_t i = 0; i < dev.size(); i++) {
        float d = 0; for (int c = 0; c < 3; c++) { std::vector<int> v; for (auto& q : im) v.push_back(q.rgba[i * 4 + c]); std::sort(v.begin(), v.end()); const int mid = v[n / 2]; o.rgba[i * 4 + c] = (uint8_t)mid; std::vector<int> e; for (int x : v) e.push_back(std::abs(x - mid)); std::sort(e.begin(), e.end()); d += (float)e[n * 6 / 10]; }
        dev[i] = d;
    }
    for (int y = 0; y < o.h; y++) for (int x = 0; x < o.w; x++) {
        float d = 0, w = 0; for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) { const int a = x + i, c = y + j; if (a < 0 || c < 0 || a >= o.w || c >= o.h) continue; const float k = i || j ? .5f : 1; d += dev[(size_t)c * o.w + a] * k; w += k; }
        o.rgba[((size_t)y * o.w + x) * 4 + 3] = (uint8_t)std::clamp((70 - d / w) * 6, 0.f, 255.f);
    }
    return o;
}
static Image crop_to(const Image& in, int w, int h) {   // fills it, cutting what sticks out
    const float k = std::max((float)w / in.w, (float)h / in.h); const int cw = std::min(in.w, (int)(w / k + .5f)), ch = std::min(in.h, (int)(h / k + .5f)); Image c; c.w = cw; c.h = ch; c.rgba.resize((size_t)cw * ch * 4);
    for (int y = 0; y < ch; y++) memcpy(&c.rgba[(size_t)y * cw * 4], &in.rgba[((size_t)(y + (in.h - ch) / 2) * in.w + (in.w - cw) / 2) * 4], (size_t)cw * 4); return resize(c, w, h);
}
Image card_art(const Mod& m, const ReadFile& read) {
    const int W = m.game == 1 ? 96 : 114, H = m.game == 1 ? 128 : 154; Image o;
    auto theirs = [&](int n) { Bytes b; Pack p; Texture t; if (read(card_pack(m.game), &b) && read_pack(b, 0, &p)) for (size_t k = 0; k < p.at.size(); k++) if (p.at[k] && rd16(&p.bytes[p.at[k] + 8]) == 0x1388 + n && read_gtx(&p.bytes[p.at[k]], p.bytes.size() - p.at[k], &t)) return decode(t); return Image{}; };
    if (!m.art.ok()) return theirs(m.art_from ? m.art_from : m.donor);
    o = crop_to(m.art, W, H); for (size_t i = 0; i < o.rgba.size(); i += 4) { for (int c = 0; c < 3; c++) o.rgba[i + c] = (uint8_t)(o.rgba[i + c] * o.rgba[i + 3] / 255); o.rgba[i + 3] = 255; }
    if (!m.frame) return o;
    int el = 0; std::vector<Bytes> rec; if (m.stat.count("element")) el = m.stat.at("element"); else if (card_records(m.game, read, &rec) && m.donor < (int)rec.size() && !rec[m.donor].empty()) el = rec[m.donor][kElement[m.game]];
    const Image f = card_frame(m.game, read, el); if (f.w == W && f.h == H) for (size_t i = 0; i < o.rgba.size(); i += 4) for (int c = 0; c < 3; c++) o.rgba[i + c] = (uint8_t)((o.rgba[i + c] * (255 - f.rgba[i + 3]) + f.rgba[i + c] * f.rgba[i + 3]) / 255);
    return o;
}
static std::string one_line(std::string s, size_t n) { for (char& c : s) if ((unsigned char)c < 32) c = ' '; if (s.size() > n) s.resize(n); return s; }
static std::string wrap(const std::string& s, size_t w) {   // the games break lines with CR LF
    std::string o, word; size_t col = 0; auto flush = [&] { if (word.empty()) return; if (col && col + 1 + word.size() > w) { o += "\r\n"; col = 0; } if (col) { o += ' '; col++; } o += word; col += word.size(); word.clear(); };
    for (char c : s) if (c == ' ') flush(); else if (c == '\n') { flush(); o += "\r\n"; col = 0; } else if ((unsigned char)c >= 32) word += c;
    flush(); return o;
}
std::vector<std::string> card_names(int game, const ReadFile& read) {
    std::vector<std::string> r; Bytes b;
    if (game == 2) { Tables t; Strings s; if (!read("game/rune.pdm", &b) || !read_tables(b, &t) || !read_strings(t.text[TEXT_NAME], &s)) return r; r.resize(300); for (size_t i = 0; i < s.s.size() && i < 300; i++) if (!t.cards[i].empty() && !s.s[i].empty()) r[i] = (const char*)s.s[i].data(); return r; }
    std::vector<Bytes> c; if (!card_records(1, read, &c)) return r; r.resize(119); const auto f = free_slots(1);
    for (int i = 1; i < 119 && i < (int)c.size(); i++) if (c[i].size() >= 0xC0 && std::find(f.begin(), f.end(), i) == f.end()) r[i] = std::string((const char*)&c[i][0x90], strnlen((const char*)&c[i][0x90], 32));
    return r;
}
static void set_stats(const Mod& m, Bytes& r) { for (const Field& f : fields(m.game)) { auto it = m.stat.find(f.key); if (it == m.stat.end() || f.at + f.size > (int)r.size()) continue; const int v = std::clamp(it->second, f.lo, f.hi); if (f.size == 4) wr32(&r[f.at], (uint32_t)v); else if (f.size == 2) wr16(&r[f.at], (uint16_t)v); else r[f.at] = (uint8_t)v; } }

Gave install(int game, const std::vector<Mod>& mods, std::map<std::string, int>* slots, const ReadFile& read, const PutFile& put) {
    Gave g; const auto free = free_slots(game); std::set<int> used; for (const Mod& m : mods) if (!m.character && slots->count(m.uid)) used.insert((*slots)[m.uid]);
    auto say = [&](const Mod& m, const std::string& s) { g.notes.push_back((m.name.empty() ? std::string("A mod") : m.name) + ": " + s); };
    uint16_t next = 30000; std::string why; Tables t2; Strings name, about, atk[3]; Pack crd[2]; std::vector<Bytes> rec[2]; Bytes b, exp; std::vector<Bytes> art; Pack ap; bool cards = false, ready = false; FxWriter fx;
    auto prepare = [&]() {
        if (ready) return cards; ready = true;
        if (!read(card_pack(game), &b) || !read_pack(b, 0, &ap)) return false;
        for (size_t i = 0; i < ap.at.size(); i++) art.push_back(ap.at[i] ? Bytes(ap.bytes.begin() + ap.at[i], ap.bytes.begin() + ap.at[i] + ap.size[i]) : Bytes{});
        if (game == 2) { if (!read("game/rune.pdm", &b) || !read_tables(b, &t2) || !read_strings(t2.text[TEXT_NAME], &name) || !read_strings(t2.text[TEXT_CARD], &about)) return false; for (int i = 0; i < 3; i++) if (!read_strings(t2.text[TEXT_ATTACK1 + i], &atk[i])) return false; }
        else { for (int k = 0; k < 2; k++) { if (!read(k ? "game/Menus.CRD" : "game/Menu.CRD", &b) || !read_pack(b, 0, &crd[k])) return false; for (size_t i = 0; i < crd[k].at.size(); i++) rec[k].push_back(crd[k].at[i] ? Bytes(crd[k].bytes.begin() + crd[k].at[i], crd[k].bytes.begin() + crd[k].at[i] + crd[k].size[i]) : Bytes{}); } if (!read("game/Exp.res", &exp)) return false; }
        return cards = true;
    };
    std::map<int, std::string> texts;   // the first game's descriptions
    for (const Mod& m : mods) {
        Creature rig; Model model; std::vector<Texture> tex; Placed pl; pl.name = m.name; pl.uid = m.uid; pl.character = m.character; pl.copies = m.copies;
        if (m.character) { g.people.push_back(pl); continue; }   // put on as the game draws them: share/person.h
        if (!prepare()) { say(m, "The disc's card tables can't be read."); continue; }
        int slot = slots->count(m.uid) ? (*slots)[m.uid] : 0; if (std::find(free.begin(), free.end(), slot) == free.end()) slot = 0;
        for (int f : free) if (!slot && !used.count(f)) slot = f;
        if (!slot) { say(m, "There's no room for more cards."); continue; }
        const std::string from = card_file(game, m.donor, false); if (!read_rig(read, from, &rig, &why)) { say(m, why); continue; }
        // Its own effects: their pictures go along in the creature's file, so they're there whenever it is.
        std::vector<Texture> also; std::vector<int> number(m.fx.size(), -1); uint16_t at = (uint16_t)(next + 200);
        for (size_t i = 0; i < m.fx.size(); i++) {
            bool used = false; for (auto& [a, v] : m.events) for (auto& e : v) used |= e.kind() == EV_FX && e.fx == (int)i; if (!used) continue;
            if (!fx.open(game, read, &why)) { say(m, why); break; } std::map<int, int> ids; const auto l = fx_made(fx.table, m.fx[i], m.fxpics);
            for (auto& [k, pic] : m.fx[i].own) if (k >= 0 && k < (int)l.size() && l[k].sprite && pic >= 0 && pic < (int)m.fxpics.size() && m.fxpics[pic].im.ok()) { ids[k] = at; for (const Image& im : fx_frames(m.fxpics[pic], fx_glows(game, l[k]))) also.push_back(encode(at++, im, GX_RGB5A3, 1)); }
            number[i] = fx.add(m.fx[i], m.fxpics, ids, &why); if (number[i] < 0) say(m, why);
        }
        auto make = [&](Creature& r, bool must) { Model mo; std::vector<Texture> t; if (!rework(m, read, &r, &why, &number) || !build(m, read, r, next, &mo, &t, &why)) { if (must) say(m, why); return Bytes{}; } if (must) { model = mo; tex = t; } t.insert(t.end(), also.begin(), also.end()); const Bytes f = write_creature(r, mo, t, &why); if (f.empty() && must) say(m, why); return f; };
        const Bytes f = make(rig, true); if (f.empty()) continue; put(card_file(game, slot, false), f);
        Creature small; if (read_rig(read, card_file(game, m.donor, true), &small, &why)) { const Bytes q = make(small, false); if (!q.empty()) put(card_file(game, slot, true), q); }
        next = (uint16_t)(also.empty() ? next + tex.size() : at);
        char s[64]; for (const char* e : {"pps", "sam"}) { char q[64]; snprintf(q, sizeof q, "sound/e%03d.%s", m.donor, e); snprintf(s, sizeof s, "sound/e%03d.%s", slot, e); Bytes d; if (read(q, &d)) put(s, d); }
        const Texture pic = encode((uint16_t)(0x1388 + slot), card_art(m, read), GX_CMPR, 1);
        if (game == 2) { snprintf(s, sizeof s, "game/card/ec%03d.gtx", slot); put(s, pic.raw); }
        size_t k = 0; for (; k < art.size(); k++) if (!art[k].empty() && rd16(&art[k][8]) == pic.id) break;
        if (game == 1) k = slot; if (k >= art.size()) art.resize(k + 1); art[k] = pic.raw;
        auto text = [](Strings& t, int i, const std::string& v) { if ((int)t.s.size() <= i) t.s.resize(i + 1); t.s[i].assign(v.begin(), v.end()); t.s[i].push_back(0); };
        if (game == 2) {
            Bytes r = t2.cards[m.donor]; if (r.size() < 0x130) { say(m, "The card it acts like isn't there."); continue; }
            wr16(&r[R_MODEL], (uint16_t)slot); wr16(&r[R_NUMBER], (uint16_t)slot); set_stats(m, r); t2.cards[slot] = r;
            text(name, slot, one_line(m.name, 28)); if (!m.about.empty()) text(about, slot, wrap(m.about, 40)); else if (m.donor < (int)about.s.size()) { if ((int)about.s.size() <= slot) about.s.resize(slot + 1); about.s[slot] = about.s[m.donor]; }
            for (int i = 0; i < 3; i++) { if ((int)atk[i].s.size() <= slot) atk[i].s.resize(slot + 1); if (!m.attack[i].empty()) text(atk[i], slot, one_line(m.attack[i], 28)); else if (m.donor < (int)atk[i].s.size()) atk[i].s[slot] = atk[i].s[m.donor]; }
        } else {
            for (int q = 0; q < 2; q++) {
                if (m.donor >= (int)rec[q].size() || rec[q][m.donor].size() < 0x100) continue; Bytes r = rec[q][m.donor]; wr16(&r[0x8C], (uint16_t)slot);
                auto str = [&](int at, int n, const std::string& v) { memset(&r[at], 0, n); memcpy(&r[at], v.data(), std::min<size_t>(v.size(), n - 1)); };
                str(0x90, 32, one_line(m.name, 28)); for (int i = 0; i < 2; i++) if (!m.attack[i].empty() && r[0xE0 + i * 16]) str(0xE0 + i * 16, 16, one_line(m.attack[i], 15)); if (q == 0) set_stats(m, r); rec[q][slot] = r;
            }
            texts[slot] = m.about;
        }
        used.insert(slot); (*slots)[m.uid] = slot; pl.slot = slot; g.cards.push_back(pl);
    }
    if (g.cards.empty()) return g;
    if (fx.changed) put("game/rune.pdg", fx.file());
    put(card_pack(game), make_pack(art));
    if (game == 2) { t2.text[TEXT_NAME] = write_strings(name); t2.text[TEXT_CARD] = write_strings(about); for (int i = 0; i < 3; i++) t2.text[TEXT_ATTACK1 + i] = write_strings(atk[i]); put("game/rune.pdm", write_tables(t2)); }
    else {
        put("game/Menu.CRD", make_pack(rec[0])); put("game/Menus.CRD", make_pack(rec[1]));
        // "RRED", the size, then how many, their numbers and where each text is.
        std::map<uint32_t, std::string> x; const uint32_t n = exp.size() > 16 ? rd16(&exp[10]) : 0; bool ok = n && 12 + n * 8 <= exp.size();
        for (uint32_t i = 0; ok && i < n; i++) { const uint32_t id = rd32(&exp[12 + i * 8]), o = rd32(&exp[16 + i * 8]); if (o >= exp.size()) { ok = false; break; } x[id] = std::string((const char*)&exp[o], strnlen((const char*)&exp[o], exp.size() - o)); }
        if (ok) { for (const Placed& p : g.cards) { std::string v = wrap(texts[p.slot], 18); if (v.empty()) for (const Mod& m : mods) if (m.uid == p.uid && x.count(m.donor)) v = x[m.donor]; x[p.slot] = v; }
            Bytes o(exp.begin(), exp.begin() + 12); wr16(&o[10], (uint16_t)x.size()); o.resize(12 + x.size() * 8); size_t i = 0; for (auto& [id, v] : x) { wr32(&o[12 + i * 8], id); wr32(&o[16 + i * 8], (uint32_t)o.size()); o.insert(o.end(), v.begin(), v.end()); o.push_back(0); i++; } while (o.size() & 31) o.push_back(0); wr32(&o[4], (uint32_t)o.size()); put("game/Exp.res", o); }
    }
    return g;
}
}  // namespace lk2
