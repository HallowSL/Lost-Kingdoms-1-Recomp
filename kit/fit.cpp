#include "fit.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace lk2 {
const char* const role_name[ROLES] = {"Hips", "Belly", "Chest", "Neck", "Head", "Left collar", "Left upper arm", "Left forearm", "Left hand", "Right collar", "Right upper arm",
    "Right forearm", "Right hand", "Left thigh", "Left shin", "Left foot", "Left toes", "Right thigh", "Right shin", "Right foot", "Right toes"};

static std::string plain(std::string s) {
    const size_t c = s.find_last_of(":|"); if (c != std::string::npos) s = s.substr(c + 1);
    std::string o; for (size_t i = 0; i < s.size(); i++) {
        const char ch = s[i]; if (ch >= 'A' && ch <= 'Z') { if (!o.empty() && o.back() != ' ' && !(i && s[i - 1] >= 'A' && s[i - 1] <= 'Z')) o += ' '; o += (char)(ch + 32); }
        else if ((ch >= 'a' && ch <= 'z')) o += ch; else if (ch >= '0' && ch <= '9') { if (!o.empty() && o.back() != ' ' && !(o.back() >= '0' && o.back() <= '9')) o += ' '; o += ch; } else if (!o.empty() && o.back() != ' ') o += ' ';
    }
    return " " + o + " ";
}
static std::vector<int> roles_by_name(const std::vector<SrcBone>& b) {
    std::vector<int> r(ROLES, -1); const int n = (int)b.size();
    std::vector<std::string> nm; for (auto& q : b) nm.push_back(plain(q.name));
    auto has = [&](int i, std::initializer_list<const char*> w) { for (auto* k : w) if (nm[i].find(k) != std::string::npos) return true; return false; };
    auto side = [&](int i) { return has(i, {" left", " l "}) ? 1 : has(i, {" right", " r "}) ? -1 : 0; };
    auto set = [&](int role, int i) { if (r[role] < 0) r[role] = i; };
    std::vector<int> spine;
    for (int i = 0; i < n; i++) {
        if (has(i, {"twist", "roll", " ik", "pole", "thumb", "index", "middle", "ring", "pinky", "little", "finger", " end ", "nub", "metacarpal"})) continue;
        const int s = side(i); const int L = s > 0 ? 0 : 1;
        if (s) {
            if (has(i, {"clavicle", "collar"}) || (has(i, {"shoulder"}) )) set(L ? R_COLLAR : L_COLLAR, i);
            else if (has(i, {"fore arm", "forearm", "lower arm", "lowerarm", "elbow", "arm lower"})) set(L ? R_ELBOW : L_ELBOW, i);
            else if (has(i, {"hand", "wrist"})) set(L ? R_HAND : L_HAND, i);
            else if (has(i, {"upper arm", "upperarm", "arm upper", " arm "})) set(L ? R_ARM : L_ARM, i);
            else if (has(i, {"toe", "ball"})) set(L ? R_TOE : L_TOE, i);
            else if (has(i, {"foot", "ankle"})) set(L ? R_FOOT : L_FOOT, i);
            else if (has(i, {"thigh", "up leg", "upper leg", "upleg", "upperleg", "leg upper", " hip "})) set(L ? R_LEG : L_LEG, i);
            else if (has(i, {"calf", "shin", "knee", "lower leg", "lowerleg", "leg lower", " leg "})) set(L ? R_KNEE : L_KNEE, i);
        } else {
            if (has(i, {"hips", "pelvis", " hip "})) set(HIPS, i);
            else if (has(i, {"spine", "chest", "torso", "abdomen", "waist"})) spine.push_back(i);
            else if (has(i, {"neck"})) set(NECK, i);
            else if (has(i, {"head"})) set(HEAD, i);
        }
    }
    if (!spine.empty()) { r[SPINE] = spine.front(); r[CHEST] = spine.back(); }
    // Some skeletons call the upper arm the shoulder.
    for (int s = 0; s < 2; s++) { const int c = s ? R_COLLAR : L_COLLAR, a = s ? R_ARM : L_ARM; if (r[a] < 0 && r[c] >= 0) { r[a] = r[c]; r[c] = -1; } }
    return r;
}
static std::vector<int> roles_by_shape(const std::vector<SrcBone>& b) {
    std::vector<int> r(ROLES, -1); const int n = (int)b.size(); if (n < 8) return r;
    std::vector<std::vector<int>> kids(n); for (int i = 0; i < n; i++) if (b[i].parent >= 0) kids[b[i].parent].push_back(i);
    float lo = 1e9f, hi = -1e9f; for (auto& q : b) { lo = std::min(lo, q.pos.y); hi = std::max(hi, q.pos.y); }
    const float H = std::max(hi - lo, 1e-6f);
    auto chain = [&](int i) { std::vector<int> c; for (; i >= 0; i = b[i].parent) c.push_back(i); std::reverse(c.begin(), c.end()); return c; };
    // A left and right pair of tips that mirror one another.
    auto mirror = [&](int i) { int k = -1; float bd = H * .12f; for (int j = 0; j < n; j++) if (j != i) { const float d = len(V3{b[i].pos.x + b[j].pos.x, b[i].pos.y - b[j].pos.y, b[i].pos.z - b[j].pos.z}); if (d < bd) { bd = d; k = j; } } return k; };
    int foot = -1, hand = -1; float fs = 1e9f, hs = 0;
    for (int i = 0; i < n; i++) if (b[i].pos.x > H * .01f && kids[i].empty()) {
        const int m = mirror(i); if (m < 0 || !kids[m].empty()) continue;
        const float y = (b[i].pos.y - lo) / H;
        if (y < .25f && y < fs) { fs = y; foot = i; }
    }
    std::vector<int> leg, leg2;
    if (foot >= 0) {
        auto cl = chain(foot), cr = chain(mirror(foot)); size_t k = 0; while (k < cl.size() && k < cr.size() && cl[k] == cr[k]) k++;
        leg.assign(cl.begin() + k, cl.end()); leg2.assign(cr.begin() + k, cr.end());
        if (leg.size() < 2 || leg.size() != leg2.size()) { leg.clear(); leg2.clear(); }
        else r[HIPS] = k ? cl[k - 1] : -1;
    }
    const int LL[4] = {L_LEG, L_KNEE, L_FOOT, L_TOE}, RR[4] = {R_LEG, R_KNEE, R_FOOT, R_TOE};
    for (size_t i = 0; i < leg.size() && i < 4; i++) { r[LL[i]] = leg[i]; r[RR[i]] = leg2[i]; }
    // Arms: the pair not of the legs that reaches furthest along its own bones.
    struct Limb { int tip, first; float reach; int used; }; std::vector<Limb> limbs;
    for (int i = 0; i < n; i++) if (b[i].pos.x > H * .05f && b[i].pos.y > lo + H * .2f && std::find(leg.begin(), leg.end(), i) == leg.end()) {
        const int m = mirror(i); if (m < 0) continue;
        auto c = chain(i), c2 = chain(m); size_t q = 0; while (q < c.size() && q < c2.size() && c[q] == c2[q]) q++;
        if (c.size() - q < 2 || c.size() != c2.size()) continue;
        Limb l{i, c[q], 0, b[c[q]].used}; for (size_t j = q + 1; j < c.size(); j++) { l.reach += len(b[c[j]].pos - b[c[j - 1]].pos); l.used += b[c[j]].used; } limbs.push_back(l);
    }
    for (const Limb& l : limbs) {
        // A cape, a sleeve or a train may hang on longer bones than the arm, but little hangs on those.
        bool thin = false; for (const Limb& o : limbs) thin |= o.reach > l.reach * .5f && l.used * (o.first == l.first ? 2 : 6) < o.used;
        if (!thin && l.reach > hs * 1.02f) { hs = l.reach; hand = l.tip; }
    }
    if (leg.empty() && hand < 0) return r;
    if (hand >= 0) {
        auto c = chain(hand), c2 = chain(mirror(hand)); size_t q = 0; while (q < c.size() && q < c2.size() && c[q] == c2[q]) q++;
        std::vector<int> a(c.begin() + q, c.end()), a2(c2.begin() + q, c2.end());
        if (a.size() == a2.size()) {
            // Long bones: the two longest in a row are the arm.
            size_t s = 0; float best = -1; for (size_t j = 0; j + 2 < a.size(); j++) { const float d = std::min(len(b[a[j + 1]].pos - b[a[j]].pos), len(b[a[j + 2]].pos - b[a[j + 1]].pos)); if (d > best * 1.15f) { best = d; s = j; } }
            if (s) { r[L_COLLAR] = a[s - 1]; r[R_COLLAR] = a2[s - 1]; }
            const int A[3] = {L_ARM, L_ELBOW, L_HAND}, B[3] = {R_ARM, R_ELBOW, R_HAND};
            for (size_t j = 0; j < 3 && s + j < a.size(); j++) { r[A[j]] = a[s + j]; r[B[j]] = a2[s + j]; }
            if (q) r[CHEST] = c[q - 1];
            if (leg.empty() && q) { int h = c[q - 1]; while (b[h].parent >= 0) h = b[h].parent; if (h != c[q - 1]) r[HIPS] = h; }   // a gown, or a tail
        }
    }
    // The head: up the middle from the chest.
    const int from = r[CHEST] >= 0 ? r[CHEST] : r[HIPS];
    if (from >= 0) {
        std::vector<int> up; int at = from;
        for (int g = 0; g < 6; g++) { int nx = -1; float by = b[at].pos.y + H * .005f; for (int j : kids[at]) if (std::fabs(b[j].pos.x) < H * .03f && b[j].pos.y > by) { by = b[j].pos.y; nx = j; } if (nx < 0) break; up.push_back(nx); at = nx; }
        if (up.size() == 1) r[HEAD] = up[0]; else if (up.size() >= 2) { r[NECK] = up[0]; r[HEAD] = up[1]; }
    }
    if (r[CHEST] == r[HIPS]) r[CHEST] = -1;
    return r;
}
std::vector<int> find_roles(const std::vector<SrcBone>& b) {
    auto r = roles_by_name(b); int got = 0; for (int q : r) got += q >= 0;
    return got >= 10 ? r : roles_by_shape(b);
}

std::vector<SrcBone> plain_bones(const Model& m) {
    std::vector<SrcBone> r; for (const Bone& q : m.bones) r.push_back({"", q.parent, q.pos}); for (const Vertex& v : m.verts) if (v.bone >= 0 && v.bone < (int)r.size()) r[v.bone].used++; return r;
}
Source from_creature(const Creature& c) {
    Source s;
    for (size_t i = 0; i < c.model.bones.size(); i++) s.bones.push_back({"bone " + std::to_string(i), c.model.bones[i].parent, c.model.bones[i].pos});
    for (const Vertex& v : c.model.verts) { SrcVert q; q.p = v.p; q.n = v.n; q.u = v.u; q.v = v.v; q.bone[0] = v.bone; q.w[0] = 1; q.colour = v.colour; s.verts.push_back(q); }
    s.tris = c.model.tris;
    const auto im = material_images(c.model, c.tex);
    for (size_t i = 0; i < c.model.mats.size(); i++) {
        SrcMat m; m.name = "texture " + std::to_string(c.model.mats[i].tex); m.two_sided = c.model.mats[i].two_sided; m.see_through = c.model.mats[i].see_through;
        for (size_t j = 0; j < i; j++) if (c.model.mats[j].tex == c.model.mats[i].tex) m.image = s.mats[j].image;
        if (m.image < 0 && im[i].ok()) { m.image = (int)s.images.size(); s.images.push_back(im[i]); }
        s.mats.push_back(m);
    }
    { const auto p = plain_bones(c.model); for (size_t i = 0; i < p.size(); i++) s.bones[i].used = p[i].used; }
    s.role = find_roles(s.bones);
    return s;
}

std::vector<int> auto_map(const Source& s, const Creature& rig) {
    std::vector<int> m(s.bones.size(), -1);
    if (s.bones.empty()) return m;
    const auto rb = plain_bones(rig.model);
    const auto a = s.role.size() == ROLES ? s.role : find_roles(s.bones), b = find_roles(rb);
    for (int r = 0; r < ROLES; r++) if (a[r] >= 0 && b[r] >= 0) m[a[r]] = b[r];
    return m;
}

static float seg_dist(V3 p, V3 a, V3 b) { const V3 d = b - a; const float l = dot(d, d); const float t = l > 0 ? std::clamp(dot(p - a, d) / l, 0.f, 1.f) : 0; return len(p - (a + d * t)); }

Model fit(const Source& s, const Creature& rig, const Fit& f) {
    Model m; m.game = rig.model.game; memcpy(m.head, rig.model.head, 32); m.bones = rig.model.bones; m.tris = s.tris;
    const int nr = (int)m.bones.size(), ns = (int)s.bones.size();
    for (size_t i = 0; i < s.mats.size(); i++) m.mats.push_back(plain_material(m.game, 0, s.mats[i].two_sided, s.mats[i].see_through));
    if (m.mats.empty()) m.mats.push_back(plain_material(m.game, 0, true));
    M34 user = euler({0, f.yaw * 3.14159265f / 180, 0}, f.move);
    std::vector<int> map(ns, -1); int mapped = 0;
    for (int i = 0; i < ns && i < (int)f.map.size(); i++) if (f.map[i] >= 0 && f.map[i] < nr) { map[i] = f.map[i]; mapped++; }

    if (mapped >= 1) {
        // The parent among the mapped bones, and the next mapped joint along, on both skeletons.
        std::vector<int> up(ns, -1), next(ns, -1); std::vector<std::vector<int>> kids(ns);
        for (int i = 0; i < ns; i++) { int p = s.bones[i].parent, g = 0; while (p >= 0 && map[p] < 0 && g++ < ns) p = s.bones[p].parent; up[i] = p; if (p >= 0 && map[i] >= 0) kids[p].push_back(i); }
        auto role_of = [&](int i) { for (int r = 0; r < (int)s.role.size(); r++) if (s.role[r] == i) return r; return -1; };
        for (int i = 0; i < ns; i++) if (map[i] >= 0) {
            const int r = role_of(i);
            if (kids[i].size() == 1) next[i] = kids[i][0];
            else for (int k : kids[i]) { const int q = role_of(k); if (q == SPINE || q == CHEST || q == NECK || q == HEAD) { next[i] = k; break; } }
            if (r == HEAD) next[i] = -1;
        }
        // How big the skeleton is beside the model: by all the limbs that have both ends.
        float ls = 0, lr = 0; for (int i = 0; i < ns; i++) if (map[i] >= 0 && next[i] >= 0) { ls += len(s.bones[next[i]].pos - s.bones[i].pos); lr += len(m.bones[map[next[i]]].pos - m.bones[map[i]].pos); }
        const float ratio = ls > 1e-6f && lr > 1e-6f ? lr / ls : 1;
        std::vector<M34> x(ns); std::vector<char> done(ns, 0);
        const std::function<void(int)> make = [&](int i) {
            if (done[i]) return; done[i] = 1; const int p = up[i]; if (p >= 0) make(p);
            if (map[i] < 0) { x[i] = p >= 0 ? x[p] : M34{}; return; }
            const V3 a = s.bones[i].pos, b = m.bones[map[i]].pos; M34 turn; float along = ratio, across = ratio * f.thick; V3 ax{0, 1, 0};
            const int r = role_of(i); const bool trunk = r == HIPS || r == SPINE || r == CHEST || r == NECK || r == HEAD;
            if (next[i] >= 0) {
                const V3 d = s.bones[next[i]].pos - a, e = m.bones[map[next[i]]].pos - b; const float dl = len(d), el = len(e);
                if (dl > 1e-6f && el > 1e-6f) { ax = norm(d); if (!f.own_shape) along = el / dl; if (trunk) along = std::clamp(along, ratio * .5f, ratio * 2); if (!trunk) turn = turn_to(d, e); }
            } else if (p >= 0 && next[p] == i && (r < 0 || r == L_HAND || r == R_HAND)) {   // hands follow the forearm; feet stay flat
                const V3 d = a - s.bones[p].pos, e = b - m.bones[map[p]].pos; if (len(d) > 1e-6f && len(e) > 1e-6f) turn = turn_to(d, e);
            }
            M34 sc; const float q[3] = {ax.x, ax.y, ax.z};
            for (int u = 0; u < 3; u++) for (int v = 0; v < 3; v++) sc.m[u][v] = (u == v ? across : 0) + (along - across) * q[u] * q[v];
            M34 t; t.m[0][3] = -a.x; t.m[1][3] = -a.y; t.m[2][3] = -a.z;
            M34 w = mul(turn, mul(sc, t)); w.m[0][3] += b.x; w.m[1][3] += b.y; w.m[2][3] += b.z; x[i] = w;
        };
        for (int i = 0; i < ns; i++) make(i);
        int root = 0; for (int i = 0; i < ns; i++) if (map[i] >= 0) { root = i; break; }
        for (const SrcVert& v : s.verts) {
            Vertex o; o.u = v.u; o.v = v.v; o.colour = v.colour; V3 p{}, n{}; float tot = 0; std::vector<std::pair<int, float>> by;
            for (int k = 0; k < 4; k++) if (v.bone[k] >= 0 && v.bone[k] < ns && v.w[k] > 0) {
                int b = v.bone[k]; if (map[b] < 0) b = up[b] >= 0 ? up[b] : root;
                p = p + point(x[b], v.p) * v.w[k]; n = n + norm(dir(x[b], v.n)) * v.w[k]; tot += v.w[k];
                bool f2 = false; for (auto& q : by) if (q.first == map[b]) { q.second += v.w[k]; f2 = true; } if (!f2) by.push_back({map[b], v.w[k]});
            }
            if (tot <= 0) { p = point(x[root], v.p); n = v.n; tot = 1; by.push_back({map[root], 1.f}); }
            o.p = point(user, p * (1 / tot)); o.n = norm(dir(user, n)); float best = -1; for (auto& q : by) if (q.second > best) { best = q.second; o.bone = q.first; }
            m.verts.push_back(o);
        }
        if (f.size != 1) { V3 c = m.bones[map[root]].pos; c.y = 0; for (Vertex& v : m.verts) v.p = c + (v.p - c) * f.size; }
        return m;
    }
    // No bones: fit it to the space the skeleton's own model takes up, and share it out among its bones.
    V3 lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f}, rl = lo, rh = hi;
    auto grow = [](V3& a, V3& b, V3 p) { a = {std::min(a.x, p.x), std::min(a.y, p.y), std::min(a.z, p.z)}; b = {std::max(b.x, p.x), std::max(b.y, p.y), std::max(b.z, p.z)}; };
    const M34 yaw = euler({0, f.yaw * 3.14159265f / 180, 0});
    for (const SrcVert& v : s.verts) grow(lo, hi, dir(yaw, v.p));
    for (const Vertex& v : rig.model.verts) grow(rl, rh, v.p);
    const float k = (rh.y - rl.y) / std::max(hi.y - lo.y, 1e-6f) * f.size;
    const V3 from{(lo.x + hi.x) / 2, lo.y, (lo.z + hi.z) / 2}, to{(rl.x + rh.x) / 2, rl.y, (rl.z + rh.z) / 2};
    // Bones that the skeleton's own model hangs on.
    std::vector<int> uses(nr, 0); for (const Vertex& v : rig.model.verts) uses[v.bone]++;
    for (const SrcVert& v : s.verts) {
        Vertex o; o.u = v.u; o.v = v.v; o.colour = v.colour; V3 d = dir(yaw, v.p) - from; o.p = V3{d.x * k * f.thick, d.y * k, d.z * k * f.thick} + to + f.move; o.n = dir(yaw, v.n);
        float best = 1e30f;
        if (f.bind == 0) for (const Vertex& q : rig.model.verts) { const V3 e = q.p - o.p; const float dd = dot(e, e) * (1.3f - .3f * dot(q.n, o.n)); if (dd < best) { best = dd; o.bone = q.bone; } }
        else for (int b = 0; b < nr; b++) if (uses[b]) {
            float dd = len(o.p - m.bones[b].pos) * 1.05f; for (int c = 0; c < nr; c++) if (m.bones[c].parent == b) dd = std::min(dd, seg_dist(o.p, m.bones[b].pos, m.bones[c].pos));
            if (dd < best) { best = dd; o.bone = b; }
        }
        m.verts.push_back(o);
    }
    return m;
}
std::vector<M34> turns(const std::vector<SrcBone>& bones, const std::vector<int>& role, const std::vector<int>& map, const Model& rig, float* ratio) {
    const int ns = (int)bones.size(); std::vector<M34> x(ns); std::vector<int> up(ns, -1), next(ns, -1); std::vector<std::vector<int>> kids(ns);
    for (int i = 0; i < ns; i++) { int p = bones[i].parent, g = 0; while (p >= 0 && map[p] < 0 && g++ < ns) p = bones[p].parent; up[i] = p; if (p >= 0 && map[i] >= 0) kids[p].push_back(i); }
    auto role_of = [&](int i) { for (int r = 0; r < (int)role.size(); r++) if (role[r] == i) return r; return -1; };
    for (int i = 0; i < ns; i++) if (map[i] >= 0) {
        if (kids[i].size() == 1) next[i] = kids[i][0];
        else for (int k : kids[i]) { const int q = role_of(k); if (q == SPINE || q == CHEST || q == NECK || q == HEAD) { next[i] = k; break; } }
        if (role_of(i) == HEAD) next[i] = -1;
    }
    float ls = 0, lr = 0;
    for (int i = 0; i < ns; i++) if (map[i] >= 0) {
        const int r = role_of(i), p = up[i]; const bool trunk = r == HIPS || r == SPINE || r == CHEST || r == NECK || r == HEAD; const V3 a = bones[i].pos, b = rig.bones[map[i]].pos;
        if (next[i] >= 0) { const V3 d = bones[next[i]].pos - a, e = rig.bones[map[next[i]]].pos - b; ls += len(d); lr += len(e); if (!trunk && len(d) > 1e-6f && len(e) > 1e-6f) x[i] = turn_to(d, e); }
        else if (p >= 0 && next[p] == i && (r < 0 || r == L_HAND || r == R_HAND)) { const V3 d = a - bones[p].pos, e = b - rig.bones[map[p]].pos; if (len(d) > 1e-6f && len(e) > 1e-6f) x[i] = turn_to(d, e); }
    }
    if (ratio) *ratio = ls > 1e-6f && lr > 1e-6f ? lr / ls : 1;
    return x;
}
}  // namespace lk2
