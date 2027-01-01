#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

#include "fit.h"
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_HDR
#include "third/stb/stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "third/stb/stb_image_write.h"

namespace lk2 {
View frame_all(const Model& m) {
    View v; V3 lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
    for (const Vertex& q : m.verts) {
        lo = {std::min(lo.x, q.p.x), std::min(lo.y, q.p.y), std::min(lo.z, q.p.z)}; hi = {std::max(hi.x, q.p.x), std::max(hi.y, q.p.y), std::max(hi.z, q.p.z)};
    }
    if (m.verts.empty()) return v;
    v.centre = (lo + hi) * .5f; const V3 s = hi - lo; v.half = std::max({s.y, s.x, s.z}) * .58f + 1; return v;
}
bool project(const View& v, int W, int H, V3 p, float* x, float* y) {
    const float cy = std::cos(v.yaw), sy = std::sin(v.yaw), cp = std::cos(v.pitch), sp = std::sin(v.pitch), k = H / (2 * v.half) * v.zoom, far_ = v.half * 5 / std::max(v.zoom, .01f);
    p = p - v.centre; const V3 a{p.x * cy - p.z * sy, p.y, p.x * sy + p.z * cy}, q{a.x, a.y * cp - a.z * sp, a.y * sp + a.z * cp}; const float per = far_ / std::max(far_ - q.z, far_ * .05f);
    *x = W * .5f + q.x * k * per; *y = H * .5f - q.y * k * per; return q.z < far_ * .95f;
}
std::vector<Image> material_images(const Model& m, const std::vector<Texture>& tex) {
    std::vector<Image> r;
    for (const Material& q : m.mats) { Image im; for (const Texture& t : tex) if (t.id == q.tex) { im = decode(t); break; } r.push_back(im); }
    return r;
}
Image draw(const Draw& d, const View& v, int w, int h, uint32_t back, int ss) {
    const int W = w * ss, H = h * ss; const Model& m = *d.m;
    std::vector<float> z((size_t)W * H, 1e9f); std::vector<uint32_t> c((size_t)W * H, back);   // RGBA, R highest
    const float cy = std::cos(v.yaw), sy = std::sin(v.yaw), cp = std::cos(v.pitch), sp = std::sin(v.pitch), k = H / (2 * v.half) * v.zoom, far_ = v.half * 5 / std::max(v.zoom, .01f);
    struct S { float x, y, z, q; V3 n; };
    std::vector<S> s(m.verts.size());
    std::vector<M34> mv(m.bones.size());
    for (size_t i = 0; i < mv.size(); i++) mv[i] = d.pose && i < d.pose->size() ? mul((*d.pose)[i], inverse(m.bones[i].rest)) : M34{};
    auto turn = [&](V3 p) { const V3 a{p.x * cy - p.z * sy, p.y, p.x * sy + p.z * cy}; return V3{a.x, a.y * cp - a.z * sp, a.y * sp + a.z * cp}; };
    for (size_t i = 0; i < s.size(); i++) {
        const Vertex& q = m.verts[i]; const M34& b = mv[q.bone]; const V3 p = turn(point(b, q.p) - v.centre);
        const float per = far_ / std::max(far_ - p.z, far_ * .05f);
        s[i] = {W * .5f + p.x * k * per, H * .5f - p.y * k * per, -p.z, per, norm(turn(dir(b, q.n)))};
    }
    const V3 light = norm({-.4f, .7f, .8f}), half_ = norm(light + V3{0, 0, 1}); static const Image around = surroundings(1);
    for (int pass = 0; pass < 2; pass++) for (const Triangle& t : m.tris) {
        const Material& mt = m.mats[t.mat]; const bool glass = mt.see_through; if (glass != (pass == 1)) continue;
        const S &a = s[t.v[0]], &b = s[t.v[1]], &e = s[t.v[2]]; const Vertex &va = m.verts[t.v[0]], &vb = m.verts[t.v[1]], &ve = m.verts[t.v[2]];
        const float ar = (b.x - a.x) * (e.y - a.y) - (b.y - a.y) * (e.x - a.x);
        if (std::fabs(ar) < 1e-6f || (ar > 0 && !mt.two_sided)) continue;
        const Image* im = d.images && t.mat < (int)d.images->size() && (*d.images)[t.mat].ok() ? &(*d.images)[t.mat] : nullptr;
        const int x0 = std::max(0, (int)std::floor(std::min({a.x, b.x, e.x}))), x1 = std::min(W - 1, (int)std::ceil(std::max({a.x, b.x, e.x})));
        const int y0 = std::max(0, (int)std::floor(std::min({a.y, b.y, e.y}))), y1 = std::min(H - 1, (int)std::ceil(std::max({a.y, b.y, e.y})));
        for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
            const float px = x + .5f, py = y + .5f;
            const float wa = ((b.x - px) * (e.y - py) - (b.y - py) * (e.x - px)) / ar, wb = ((e.x - px) * (a.y - py) - (e.y - py) * (a.x - px)) / ar, wc = 1 - wa - wb;
            if (wa < 0 || wb < 0 || wc < 0) continue;
            const float zz = wa * a.z + wb * b.z + wc * e.z; const size_t o = (size_t)y * W + x; if (zz >= z[o]) continue;
            const float q = wa * a.q + wb * b.q + wc * e.q; float col[4] = {200, 200, 205, 255};
            if (im) {
                float u = (wa * a.q * va.u + wb * b.q * vb.u + wc * e.q * ve.u) / q, vv = (wa * a.q * va.v + wb * b.q * vb.v + wc * e.q * ve.v) / q;
                auto edge = [&](float t) { if (mt.wrap == 0) return std::clamp(t, .5f / im->w, .999f); if (mt.wrap == 2) { const float k = t - 2 * std::floor(t / 2); return k > 1 ? 2 - k : k; } return t - std::floor(t); };
                u = edge(u) * im->w - .5f; vv = edge(vv) * im->h - .5f;
                const int iu = (int)std::floor(u), iv = (int)std::floor(vv); const float fu = u - iu, fv = vv - iv; col[0] = col[1] = col[2] = col[3] = 0;
                for (int j = 0; j < 4; j++) {
                    const uint8_t* p = &im->rgba[((size_t)((iv + (j >> 1) + im->h) % im->h) * im->w + (iu + (j & 1) + im->w) % im->w) * 4];
                    const float f = (j & 1 ? fu : 1 - fu) * (j >> 1 ? fv : 1 - fv); for (int i = 0; i < 4; i++) col[i] += p[i] * f;
                }
                if (col[3] < (glass ? 8 : 128)) continue;
            }
            const V3 n = norm(a.n * wa + b.n * wb + e.n * wc); const float l = .55f + .6f * std::max(0.f, dot(n, light));
            if (mt.reflect > 0) { const int ex = std::clamp((int)((n.x * .5f + .5f) * 63), 0, 63), ey = std::clamp((int)((.5f - n.y * .5f) * 63), 0, 63); for (int i = 0; i < 3; i++) col[i] += around.rgba[(ey * 64 + ex) * 4 + i] * mt.reflect / l; }
            if (mt.shine > 0) { const float q2 = std::max(0.f, dot(n, half_)), c2 = q2 * q2, k0 = mt.sharp / 2; const float s_ = std::min(1.f, mt.shine * c2 / std::max(k0 + (1 - k0) * c2, 1e-4f)) * 255; for (int i = 0; i < 3; i++) col[i] += s_ / l; }
            if (t.mat == d.glow) { col[0] = col[0] * .55f + 110; col[1] = col[1] * .55f + 62; col[2] = col[2] * .55f + 18; }
            uint32_t r = 0; const float al = glass ? col[3] / 255 : 1; const uint32_t was = c[o];
            for (int i = 0; i < 3; i++) r = r << 8 | (uint32_t)std::min(255.f, col[i] * l * al + (was >> (24 - 8 * i) & 255) * (1 - al));
            c[o] = r << 8 | std::max<uint32_t>(was & 255, (uint32_t)(al * 255)); if (!glass || al > .9f) z[o] = zz;
        }
    }
    Image o; o.w = w; o.h = h; o.rgba.resize((size_t)w * h * 4);
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        uint32_t t[4] = {}, al = 0;
        for (int j = 0; j < ss * ss; j++) { const uint32_t p = c[(size_t)(y * ss + j / ss) * W + x * ss + j % ss], pa = p & 255; for (int i = 0; i < 3; i++) t[i] += (p >> (24 - 8 * i) & 255) * pa; al += pa; }
        uint8_t* q = &o.rgba[((size_t)y * w + x) * 4]; for (int i = 0; i < 3; i++) q[i] = (uint8_t)(al ? t[i] / al : 0); q[3] = (uint8_t)(al / (ss * ss));
    }
    return o;
}
int pick_material(const Draw& d, const View& v, int w, int h, float x, float y) {
    const Model& m = *d.m; std::vector<M34> mv(m.bones.size()); for (size_t i = 0; i < mv.size(); i++) mv[i] = d.pose && i < d.pose->size() ? mul((*d.pose)[i], inverse(m.bones[i].rest)) : M34{};
    const V3 back{std::sin(v.yaw) * std::cos(v.pitch), std::sin(v.pitch), std::cos(v.yaw) * std::cos(v.pitch)}; std::vector<std::array<float, 3>> s(m.verts.size());
    for (size_t i = 0; i < s.size(); i++) { const V3 p = point(mv[m.verts[i].bone], m.verts[i].p); if (!project(v, w, h, p, &s[i][0], &s[i][1])) s[i][0] = -1e6f; s[i][2] = dot(p, back); }
    int best = -1; float near_ = -1e30f;
    for (const Triangle& t : m.tris) { const auto &a = s[t.v[0]], &b = s[t.v[1]], &e = s[t.v[2]]; const float ar = (b[0] - a[0]) * (e[1] - a[1]) - (b[1] - a[1]) * (e[0] - a[0]); if (std::fabs(ar) < 1e-6f || (ar > 0 && !m.mats[t.mat].two_sided)) continue;
        const float wa = ((b[0] - x) * (e[1] - y) - (b[1] - y) * (e[0] - x)) / ar, wb = ((e[0] - x) * (a[1] - y) - (e[1] - y) * (a[0] - x)) / ar, wc = 1 - wa - wb; if (wa < 0 || wb < 0 || wc < 0) continue; const float z = wa * a[2] + wb * b[2] + wc * e[2]; if (z > near_) { near_ = z; best = t.mat; } }
    return best;
}
Bytes png(const Image& im) {
    Bytes b; stbi_write_png_to_func([](void* c, void* d, int n) { auto* o = (Bytes*)c; o->insert(o->end(), (uint8_t*)d, (uint8_t*)d + n); }, &b, im.w, im.h, 4, im.rgba.data(), im.w * 4); return b;
}
bool save_png(const std::string& path, const Image& im) { return im.ok() && spit(path, png(im)); }
bool load_image(const uint8_t* p, size_t n, Image* im) {
    int c = 0; uint8_t* d = stbi_load_from_memory(p, (int)n, &im->w, &im->h, &c, 4); if (!d) { *im = {}; return false; }
    im->rgba.assign(d, d + (size_t)im->w * im->h * 4); stbi_image_free(d); return true;
}
bool load_image(const std::string& path, Image* im) { const Bytes b = slurp(path); return !b.empty() && load_image(b.data(), b.size(), im); }
}  // namespace lk2
