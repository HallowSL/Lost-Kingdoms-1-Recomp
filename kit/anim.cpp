#include "anim.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <set>

namespace lk2 {
static bool fail(std::string* w, const std::string& s) { if (w) *w = s; return false; }
static constexpr float kPi = 3.14159265f, kFps = 30, kLongest = 900;

const std::vector<Slot>& slots(int game) {
    static const std::vector<Slot> s{
        {5, "Standing", "Over and over while it waits."}, {6, "Standing, now and then", "A change from just standing."}, {7, "Extra 7", "Different from creature to creature, often a turn."}, {8, "Extra 8", "Different from creature to creature."}, {9, "Extra 9", "Different from creature to creature."},
        {10, "Walking", "Over and over."}, {11, "Running", "Over and over."}, {12, "Step to one side", ""}, {13, "Step to the other side", ""}, {14, "Jumping back", ""},
        {15, "Hit from the front", ""}, {16, "Hit from behind", ""}, {17, "Hit from one side", ""}, {18, "Hit from the other side", ""},
        {19, "Knocked back", "Off its feet; landing follows."}, {20, "Landing on its back", ""}, {21, "Getting up", ""}, {22, "Knocked forward", "Off its feet; landing follows."}, {23, "Landing on its front", ""}, {24, "Getting up from its front", ""}, {25, "Dying", ""},
        {35, "Attack 1", "The hit comes at a set moment, so it's best kept as long as the original."}, {36, "Attack 2", "The hit comes at a set moment, so it's best kept as long as the original."}, {37, "Attack, extra 37", ""}, {38, "Attack, extra 38", ""}, {39, "Attack, extra 39", ""}, {40, "Appearing", "As it comes out of its card."}};
    (void)game; return s;
}
std::string slot_name(int game, int n) { for (auto& s : slots(game)) if (s.number == n) return s.name; return "Animation " + std::to_string(n); }

// ---- Turns
static Q quat(const M34& a) {   // of its turning part, whatever its size
    float r[3][3]; for (int j = 0; j < 3; j++) { const V3 c = norm({a.m[0][j], a.m[1][j], a.m[2][j]}); r[0][j] = c.x; r[1][j] = c.y; r[2][j] = c.z; }
    Q q; const float t = r[0][0] + r[1][1] + r[2][2];
    if (t > 0) { const float s = std::sqrt(t + 1) * 2; q = {(r[2][1] - r[1][2]) / s, (r[0][2] - r[2][0]) / s, (r[1][0] - r[0][1]) / s, s / 4}; }
    else { const int i = r[0][0] > r[1][1] ? r[0][0] > r[2][2] ? 0 : 2 : r[1][1] > r[2][2] ? 1 : 2, j = (i + 1) % 3, k = (i + 2) % 3; const float s = std::sqrt(std::max(1 + r[i][i] - r[j][j] - r[k][k], 1e-9f)) * 2; float v[3]; v[i] = s / 4; v[j] = (r[j][i] + r[i][j]) / s; v[k] = (r[k][i] + r[i][k]) / s; q = {v[0], v[1], v[2], (r[k][j] - r[j][k]) / s}; }
    const float n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w); if (!(n > 1e-6f)) return {}; return {q.x / n, q.y / n, q.z / n, q.w / n};
}
M34 matrix(Q q) {
    const float n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w); if (!(n > 1e-6f)) return {}; q = {q.x / n, q.y / n, q.z / n, q.w / n}; M34 m;
    m.m[0][0] = 1 - 2 * (q.y * q.y + q.z * q.z); m.m[0][1] = 2 * (q.x * q.y - q.z * q.w); m.m[0][2] = 2 * (q.x * q.z + q.y * q.w);
    m.m[1][0] = 2 * (q.x * q.y + q.z * q.w); m.m[1][1] = 1 - 2 * (q.x * q.x + q.z * q.z); m.m[1][2] = 2 * (q.y * q.z - q.x * q.w);
    m.m[2][0] = 2 * (q.x * q.z - q.y * q.w); m.m[2][1] = 2 * (q.y * q.z + q.x * q.w); m.m[2][2] = 1 - 2 * (q.x * q.x + q.y * q.y); return m;
}
Q blend(Q a, Q b, float t) { const float d = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w, s = d < 0 ? -t : t, r = 1 - t; return {a.x * r + b.x * s, a.y * r + b.y * s, a.z * r + b.z * s, a.w * r + b.w * s}; }
static void put(std::vector<int16_t>& v, Q q) { for (float f : {q.x, q.y, q.z, q.w}) v.push_back((int16_t)std::lround(std::clamp(f, -1.f, 1.f) * 32767)); }
// About x, then y, then z, as near as can be to the last one: the games go straight from one to the next.
static V3 angles(const M34& a, V3 last) {
    float r[3][3]; for (int j = 0; j < 3; j++) { const V3 c = norm({a.m[0][j], a.m[1][j], a.m[2][j]}); r[0][j] = c.x; r[1][j] = c.y; r[2][j] = c.z; }
    const float s = std::clamp(-r[2][0], -1.f, 1.f); V3 e; e.y = std::asin(s);
    if (std::fabs(s) > .99995f) { e.z = last.z; e.x = s > 0 ? std::atan2(r[0][1], r[1][1]) + last.z : std::atan2(-r[0][1], r[1][1]) - last.z; }   // straight up or down: only the two together count
    else { e.x = std::atan2(r[2][1], r[2][2]); e.z = std::atan2(r[1][0], r[0][0]); }
    auto near = [](float v, float to) { return v + std::round((to - v) / (2 * kPi)) * 2 * kPi; }; auto off = [&](V3 v) { return std::fabs(v.x - last.x) + std::fabs(v.y - last.y) + std::fabs(v.z - last.z); };
    V3 p{near(e.x, last.x), near(e.y, last.y), near(e.z, last.z)}, q{near(e.x + kPi, last.x), near(kPi - e.y, last.y), near(e.z + kPi, last.z)}; return off(p) <= off(q) ? p : q;
}

// ---- Reading them
// world(f, i): where bone i is in picture f. rest: where it is at rest.
void sample(ClipSet* s, Clip* c, int frames, const std::vector<M34>& rest, const std::function<void(int, std::vector<M34>*)>& world) {
    const int n = (int)s->bones.size(); std::vector<M34> un, w(n); for (auto& r : rest) un.push_back(inverse(r)); c->frames = frames; std::vector<Q> last(n);
    for (int f = 0; f <= frames; f++) {
        world(f, &w);
        for (int i = 0; i < n; i++) { Q q = quat(mul(w[i], un[i])); if (f && q.x * last[i].x + q.y * last[i].y + q.z * last[i].z + q.w * last[i].w < 0) q = {-q.x, -q.y, -q.z, -q.w}; last[i] = q; put(c->turn, q); }
        const M34 d = mul(w[s->base], un[s->base]); const float k = len({d.m[0][0], d.m[1][0], d.m[2][0]}); c->at.push_back(V3{w[s->base].m[0][3], w[s->base].m[1][3], w[s->base].m[2][3]} * (k > 1e-9f ? 1 / k : 1));
    }
}
void settle(ClipSet* s) { s->role = find_roles(s->bones); s->base = s->role[HIPS] >= 0 ? s->role[HIPS] : 0; if (s->role[HIPS] < 0) for (size_t i = 0; i < s->bones.size(); i++) if (s->bones[i].parent < 0) { s->base = (int)i; break; } }

ClipSet clips_of(const Creature& c, int number) {
    ClipSet s; s.bones = plain_bones(c.model); for (size_t i = 0; i < s.bones.size(); i++) s.bones[i].name = "bone " + std::to_string(i); settle(&s);
    for (const Anim& a : c.anims) if (a.number == number && !a.tracks.empty()) {
        Anim still = a; const auto go = a.tracks[0].move; still.tracks[0].move = {Key{}}; still.tracks[0].turn = {Key{}}; std::vector<M34> rest; for (auto& b : c.model.bones) rest.push_back(b.rest);
        Clip k; k.name = slot_name(c.model.game, number); sample(&s, &k, std::max(1, (int)a.frames), rest, [&](int f, std::vector<M34>* out) { *out = pose(c, still, (float)f); });
        for (int f = 0; f <= k.frames; f++) k.travel.push_back(at(go.data(), go.size(), (float)f, true)); s.clips.push_back(std::move(k));
    }
    return s;
}

// ---- Onto a skeleton
static float rest_length(const std::vector<V3>& p, const int* r, int n) { float l = 0; for (int i = 0; i + 1 < n; i++) l += len(p[r[i + 1]] - p[r[i]]); return l; }
static std::vector<Key> line(const std::vector<V3>& v, float slack) {   // as few keys as will do, curving from one to the next
    const int n = (int)v.size(); std::vector<char> keep(n, 0); keep[0] = keep[n - 1] = 1; std::vector<V3> d(n); for (int i = 0; i < n; i++) { const int a = std::max(i - 1, 0), b = std::min(i + 1, n - 1); if (b > a) d[i] = (v[b] - v[a]) * (1.f / (b - a)); }
    const std::function<void(int, int)> cut = [&](int a, int b) {
        float worst = slack; int at = -1; const float l = (float)(b - a);
        for (int i = a + 1; i < b; i++) { const float s = (i - a) / l, s2 = s * s, s3 = s2 * s; const V3 e = v[i] - (v[a] * (2 * s3 - 3 * s2 + 1) + d[a] * ((s3 - 2 * s2 + s) * l) + v[b] * (3 * s2 - 2 * s3) + d[b] * ((s3 - s2) * l)); const float q = std::max({std::fabs(e.x), std::fabs(e.y), std::fabs(e.z)}); if (q > worst) { worst = q; at = i; } }
        if (at >= 0) { keep[at] = 1; cut(a, at); cut(at, b); } };
    float all = 0; for (const V3& q : v) { const V3 e = q - v[0]; all = std::max({all, std::fabs(e.x), std::fabs(e.y), std::fabs(e.z)}); } if (all < slack) return {{0, v[0], {}, {}}};
    cut(0, n - 1); std::vector<Key> k; for (int i = 0; i < n; i++) if (keep[i]) k.push_back({(float)i, v[i], {}, {}});
    for (size_t i = 0; i + 1 < k.size(); i++) { const float l = k[i + 1].t - k[i].t; k[i].out = d[(int)k[i].t] * l; k[i + 1].in = d[(int)k[i + 1].t] * l; } return k;
}
static std::vector<Key> straight(const std::vector<V3>& v, float slack) {
    const int n = (int)v.size(); std::vector<char> keep(n, 0); keep[0] = keep[n - 1] = 1;
    const std::function<void(int, int)> cut = [&](int a, int b) { float worst = slack; int at = -1; for (int i = a + 1; i < b; i++) { const V3 e = v[i] - (v[a] + (v[b] - v[a]) * ((float)(i - a) / (b - a))); const float d = std::max({std::fabs(e.x), std::fabs(e.y), std::fabs(e.z)}); if (d > worst) { worst = d; at = i; } } if (at >= 0) { keep[at] = 1; cut(a, at); cut(at, b); } };
    cut(0, n - 1); std::vector<Key> k; for (int i = 0; i < n; i++) if (keep[i]) k.push_back({(float)i, v[i], {}, {}}); if (k.size() == 2 && len(k[1].v - k[0].v) < slack) k.pop_back(); return k;
}
Anim retarget(const Creature& rig, const Anim& old, const ClipSet& s, int clip, const std::vector<int>& given, const Move& m) {
    if (clip < 0 || clip >= (int)s.clips.size() || old.tracks.empty()) return old;
    const Clip& c = s.clips[clip]; const int ns = (int)s.bones.size(), nr = (int)rig.model.bones.size(); const auto rb = plain_bones(rig.model); const auto rr = find_roles(rb);
    Anim a = old; a.frames = (float)std::clamp((int)std::lround(m.seconds > 0 ? m.seconds * kFps : old.frames), 1, 1000); const int N = (int)a.frames;
    const float from = std::clamp(std::min(m.begin, m.end), 0.f, 1.f) * c.frames, to = std::clamp(std::max(m.begin, m.end), 0.f, 1.f) * c.frames;
    auto was = [&](int f) { return old.frames * f / N; }; auto is = [&](int f) { return from + (to - from) * f / N; };
    std::vector<int> map = given; if ((int)map.size() != ns) { map.assign(ns, -1); for (int r = 0; r < ROLES; r++) if (s.role[r] >= 0 && rr[r] >= 0) map[s.role[r]] = rr[r]; }
    // The skeleton's own way round, turned to where the clip faces.
    const M34 yaw = euler({0, m.yaw * kPi / 180, 0}), back = inverse(yaw); std::vector<SrcBone> sb = s.bones; for (auto& b : sb) b.pos = dir(yaw, b.pos);
    float ratio = 1; std::vector<M34> un = turns(sb, s.role, map, rig.model, &ratio); for (M34& t : un) t = inverse(t);
    std::vector<int> by(nr, -1); for (int i = 0; i < ns; i++) if (map[i] >= 0 && map[i] < nr && by[map[i]] < 0) by[map[i]] = i;
    int base = map[s.base]; if (base < 0) { for (const Track& t : old.tracks) if (t.bone >= 0) { base = t.bone; break; } }
    // How high the hips go: by the legs, if both have them, so that the feet meet the ground.
    float sy = sb[s.base].pos.y, ty = base >= 0 ? rb[base].pos.y : 0; const int L[3] = {L_LEG, L_KNEE, L_FOOT}; bool legs = true; int a3[3], b3[3]; for (int i = 0; i < 3; i++) { a3[i] = s.role[L[i]]; b3[i] = rr[L[i]]; legs = legs && a3[i] >= 0 && b3[i] >= 0 && map[a3[i]] == b3[i]; }
    if (legs) { std::vector<V3> p, q; for (auto& b : sb) p.push_back(b.pos); for (auto& b : rb) q.push_back(b.pos); const float l0 = rest_length(p, a3, 3), l1 = rest_length(q, b3, 3); if (l0 > 1e-6f) { ratio = l1 / l0; sy = p[a3[2]].y; ty = q[b3[2]].y; } }
    auto turned = [&](float f, int i) { const int k = std::min((int)f, c.frames), k2 = std::min(k + 1, c.frames); auto q = [&](int j) { const int16_t* v = &c.turn[((size_t)j * ns + i) * 4]; return Q{v[0] / 32767.f, v[1] / 32767.f, v[2] / 32767.f, v[3] / 32767.f}; }; return mul(yaw, mul(matrix(blend(q(k), q(k2), f - k)), back)); };
    auto path = [&](const std::vector<V3>& v, float f) { const int k = std::min((int)f, (int)v.size() - 1), k2 = std::min(k + 1, (int)v.size() - 1); return dir(yaw, v[k] + (v[k2] - v[k]) * (f - k)); };
    const V3 first = path(c.at, from), last = path(c.at, to), sr = sb[s.base].pos, tr = base >= 0 ? rb[base].pos : V3{};
    const size_t nt = a.tracks.size(); std::vector<std::vector<V3>> mv(nt), tu(nt), sc(nt); std::vector<V3> lastly(nt);
    for (size_t t = 0; t < nt; t++) lastly[t] = at(old.tracks[t].turn.data(), old.tracks[t].turn.size(), 0, true);
    for (int f = 0; f <= N; f++) {
        std::vector<M34> w(nt); const float g = is(f), h = was(f), part = to > from ? (g - from) / (to - from) : 0;
        for (size_t t = 0; t < nt; t++) {
            const Track& o = old.tracks[t]; V3 p = at(o.move.data(), o.move.size(), h, true), r = at(o.turn.data(), o.turn.size(), h, true); const V3 z = o.scale.empty() ? V3{1, 1, 1} : at(o.scale.data(), o.scale.size(), h, false);
            if (t == 0) {   // what moves the creature itself
                if (m.travel == 2) p = {}; else if (m.travel == 1) { p = !c.travel.empty() ? (path(c.travel, g) - path(c.travel, from)) * ratio : (last - first) * (part * ratio); p.y = 0; }
                mv[t].push_back(p); tu[t].push_back(r); sc[t].push_back(z); continue;   // and isn't part of the pose
            }
            const M34 up = o.parent > 0 ? w[o.parent] : M34{}; const int s1 = o.bone >= 0 && o.bone < nr ? by[o.bone] : -1;
            if (s1 >= 0 || o.bone == base) {
                M34 want = s1 >= 0 ? mul(turned(g, s1), mul(un[s1], rig.model.bones[o.bone].rest)) : mul(up, euler(r));
                V3 at_ = point(up, p);
                if (o.bone == base) { V3 q = path(c.at, g); if (c.travel.empty()) { const V3 d = (last - first) * part; q.x -= d.x; q.z -= d.z; } at_ = {tr.x + (q.x - sr.x) * ratio, ty + (q.y - sy) * ratio, tr.z + (q.z - sr.z) * ratio}; if (c.travel.empty()) { at_.x = tr.x + (q.x - first.x) * ratio; at_.z = tr.z + (q.z - first.z) * ratio; } }
                want.m[0][3] = at_.x; want.m[1][3] = at_.y; want.m[2][3] = at_.z; M34 l = mul(inverse(up), want); r = angles(l, lastly[t]); p = {l.m[0][3], l.m[1][3], l.m[2][3]};
            }
            lastly[t] = r; w[t] = mul(up, euler(r, p, z)); mv[t].push_back(p); tu[t].push_back(r); sc[t].push_back(z);
        }
    }
    for (size_t t = 0; t < nt; t++) { a.tracks[t].move = line(mv[t], t ? .8f : 2); a.tracks[t].turn = line(tu[t], .008f); a.tracks[t].scale = straight(sc[t], .002f); }
    return a;
}

bool same_bones(const Model& a, const Model& b) { bool r = a.bones.size() == b.bones.size(); for (size_t i = 0; i < a.bones.size() && r; i++) r = a.bones[i].parent == b.bones[i].parent && len(a.bones[i].pos - b.bones[i].pos) < 3; return r; }
Anim stretch(const Anim& old, const Anim& by, const Move& m) {   // between creatures with the same bones
    if (by.tracks.size() != old.tracks.size()) return old; Anim a = old; const size_t nt = a.tracks.size(); a.frames = (float)std::clamp((int)std::lround(m.seconds > 0 ? m.seconds * kFps : old.frames), 1, 1000); const int N = (int)a.frames;
    const float from = std::clamp(std::min(m.begin, m.end), 0.f, 1.f) * by.frames, to = std::clamp(std::max(m.begin, m.end), 0.f, 1.f) * by.frames;
    for (size_t t = 0; t < nt; t++) {
        const Track& q = by.tracks[t]; const Track& o = old.tracks[t]; a.tracks[t].bone = q.bone; a.tracks[t].parent = q.parent; std::vector<V3> mv, tu, sc; const V3 first = at(q.move.data(), q.move.size(), from, true);
        for (int f = 0; f <= N; f++) { const float g = from + (to - from) * f / N; V3 p = at(q.move.data(), q.move.size(), g, true); if (t == 0) p = m.travel == 2 ? V3{} : m.travel == 1 ? p - first : at(o.move.data(), o.move.size(), old.frames * f / N, true); mv.push_back(p); tu.push_back(at(q.turn.data(), q.turn.size(), g, true)); sc.push_back(q.scale.empty() ? V3{1, 1, 1} : at(q.scale.data(), q.scale.size(), g, false)); }
        a.tracks[t].move = line(mv, t ? .8f : 2); a.tracks[t].turn = line(tu, .008f); a.tracks[t].scale = straight(sc, .002f);
    }
    return a;
}

static void wrv(Bytes& b, V3 v) { for (float f : {v.x, v.y, v.z}) { uint32_t u; memcpy(&u, &f, 4); const size_t n = b.size(); b.resize(n + 4); wr32(&b[n], u); } }
Bytes write_anim(const Anim& a, const Bytes& old) {
    const size_t n = a.tracks.size(); Bytes b(8 + n * 32, 0); if (old.size() >= 4) memcpy(&b[0], &old[0], 4); wr16(&b[4], (uint16_t)n); wr16(&b[6], (uint16_t)a.frames); while (b.size() & 7) b.push_back(0);
    for (size_t t = 0; t < n; t++) {
        const Track& k = a.tracks[t]; uint8_t w[32] = {}; wr16(w, k.bone < 0 ? 0xFFFF : (uint16_t)k.bone); wr16(w + 2, (uint16_t)t); const std::vector<Key>* part[3] = {&k.move, &k.turn, &k.scale};
        for (int i = 0; i < 3; i++) {
            std::vector<Key> v = *part[i]; if (v.empty()) v.push_back({0, i == 2 ? V3{1, 1, 1} : V3{}, {}, {}}); wr16(w + 4 + i * 2, (uint16_t)v.size()); wr32(w + 12 + i * 4, (uint32_t)b.size());
            for (size_t j = 0; j < v.size(); j++) { const size_t at = b.size(); b.resize(at + 4); wr16(&b[at], (uint16_t)v[j].t); wr16(&b[at + 2], j + 1 < v.size() ? (uint16_t)(v[j + 1].t - v[j].t) : 0xFFFF); wrv(b, v[j].v); if (i < 2) { wrv(b, v[j].in); wrv(b, v[j].out); } }
            while (b.size() & 7) b.push_back(0);
        }
        for (size_t j = t + 1; j < n; j++) if (a.tracks[j].parent == (int)t) { wr32(w + 24, (uint32_t)(8 + j * 32)); break; }
        for (size_t j = t + 1; j < n; j++) if (a.tracks[j].parent == k.parent) { wr32(w + 28, (uint32_t)(8 + j * 32)); break; }
        memcpy(&b[8 + t * 32], w, 32);
    }
    while (b.size() & 31) b.push_back(0); return b;
}

// ---- In a card's file
static void l32(Bytes& b, uint32_t v) { for (int i = 0; i < 4; i++) b.push_back((uint8_t)(v >> i * 8)); }
static void lf(Bytes& b, float f) { uint32_t v; memcpy(&v, &f, 4); l32(b, v); }
static void ls(Bytes& b, const std::string& s) { l32(b, (uint32_t)s.size()); b.insert(b.end(), s.begin(), s.end()); }
Bytes pack_clips(const ClipSet& s) {
    Bytes b; l32(b, 1); ls(b, s.name); l32(b, (uint32_t)s.bones.size()); for (auto& q : s.bones) { ls(b, q.name); l32(b, (uint32_t)q.parent); for (float f : {q.pos.x, q.pos.y, q.pos.z}) lf(b, f); } for (int r : s.role) l32(b, (uint32_t)r); l32(b, (uint32_t)s.base); l32(b, (uint32_t)s.clips.size());
    for (auto& c : s.clips) { ls(b, c.name); l32(b, (uint32_t)c.frames); for (V3 p : c.at) for (float f : {p.x, p.y, p.z}) lf(b, f); for (int16_t v : c.turn) { b.push_back((uint8_t)v); b.push_back((uint8_t)((uint16_t)v >> 8)); } } return b;
}
bool unpack_clips(const Bytes& b, ClipSet* s) {
    size_t p = 0; bool ok = true; auto u = [&]() -> uint32_t { if (p + 4 > b.size()) { ok = false; return 0; } p += 4; return b[p - 4] | b[p - 3] << 8 | b[p - 2] << 16 | (uint32_t)b[p - 1] << 24; }; auto f = [&] { const uint32_t v = u(); float r; memcpy(&r, &v, 4); return std::isfinite(r) ? r : 0.f; };
    auto str = [&] { const uint32_t n = u(); if (n > 4096 || p + n > b.size()) { ok = false; return std::string(); } p += n; return std::string((const char*)&b[p - n], n); };
    *s = {}; if (u() != 1) return false; s->name = str(); const uint32_t n = u(); if (!ok || !n || n > 2000) return false; s->bones.resize(n); for (auto& q : s->bones) { q.name = str(); q.parent = (int)u(); q.pos.x = f(); q.pos.y = f(); q.pos.z = f(); if (!ok || q.parent < -1 || q.parent >= (int)n) return false; }
    for (uint32_t i = 0; i < n; i++) { int k = (int)i; uint32_t g = 0; while (k >= 0 && g++ <= n) k = s->bones[k].parent; if (g > n) return false; }
    s->role.resize(ROLES); for (int& r : s->role) { r = (int)u(); if (r < -1 || r >= (int)n) return false; } s->base = (int)u(); const uint32_t c = u(); if (!ok || s->base < 0 || s->base >= (int)n || c > 500) return false; s->clips.resize(c);
    for (auto& q : s->clips) { q.name = str(); const uint32_t k = u(); if (!ok || !k || k > kLongest || p + (uint64_t)(k + 1) * (12 + n * 8) > b.size()) return false; q.frames = (int)k; q.at.resize(k + 1); for (V3& v : q.at) { v.x = f(); v.y = f(); v.z = f(); } q.turn.resize((size_t)(k + 1) * n * 4); for (int16_t& v : q.turn) { v = (int16_t)(b[p] | b[p + 1] << 8); p += 2; } }
    return ok;
}
}  // namespace lk2
