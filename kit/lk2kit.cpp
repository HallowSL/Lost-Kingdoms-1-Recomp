#include "lk2kit.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <set>

namespace lk2 {
uint32_t rd32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
uint16_t rd16(const uint8_t* p) { return (uint16_t)(p[0] << 8 | p[1]); }
void wr32(uint8_t* p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
void wr16(uint8_t* p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static float rdf(const uint8_t* p) { uint32_t v = rd32(p); float f; memcpy(&f, &v, 4); return f; }
V3 rdv(const uint8_t* p) { return {rdf(p), rdf(p + 4), rdf(p + 8)}; }
static size_t up32(size_t n) { return (n + 31) & ~(size_t)31; }
static void pad(Bytes& b, size_t a = 32) { while (b.size() % a) b.push_back(0); }

float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float len(V3 a) { return std::sqrt(dot(a, a)); }
V3 norm(V3 a) { const float l = len(a); return l > 1e-12f ? a * (1 / l) : V3{0, 1, 0}; }
M34 mul(const M34& a, const M34& b) {
    M34 r;
    for (int i = 0; i < 3; i++) for (int j = 0; j < 4; j++) {
        r.m[i][j] = a.m[i][0] * b.m[0][j] + a.m[i][1] * b.m[1][j] + a.m[i][2] * b.m[2][j];
        if (j == 3) r.m[i][j] += a.m[i][3];
    }
    return r;
}
V3 point(const M34& a, V3 v) {
    return {a.m[0][0] * v.x + a.m[0][1] * v.y + a.m[0][2] * v.z + a.m[0][3], a.m[1][0] * v.x + a.m[1][1] * v.y + a.m[1][2] * v.z + a.m[1][3],
            a.m[2][0] * v.x + a.m[2][1] * v.y + a.m[2][2] * v.z + a.m[2][3]};
}
V3 dir(const M34& a, V3 v) {
    return {a.m[0][0] * v.x + a.m[0][1] * v.y + a.m[0][2] * v.z, a.m[1][0] * v.x + a.m[1][1] * v.y + a.m[1][2] * v.z,
            a.m[2][0] * v.x + a.m[2][1] * v.y + a.m[2][2] * v.z};
}
M34 inverse(const M34& a) {
    const auto& m = a.m;
    const float d = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
                    m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
    const float k = std::fabs(d) > 1e-20f ? 1 / d : 0;
    M34 r;
    r.m[0][0] = (m[1][1] * m[2][2] - m[1][2] * m[2][1]) * k; r.m[0][1] = (m[0][2] * m[2][1] - m[0][1] * m[2][2]) * k; r.m[0][2] = (m[0][1] * m[1][2] - m[0][2] * m[1][1]) * k;
    r.m[1][0] = (m[1][2] * m[2][0] - m[1][0] * m[2][2]) * k; r.m[1][1] = (m[0][0] * m[2][2] - m[0][2] * m[2][0]) * k; r.m[1][2] = (m[0][2] * m[1][0] - m[0][0] * m[1][2]) * k;
    r.m[2][0] = (m[1][0] * m[2][1] - m[1][1] * m[2][0]) * k; r.m[2][1] = (m[0][1] * m[2][0] - m[0][0] * m[2][1]) * k; r.m[2][2] = (m[0][0] * m[1][1] - m[0][1] * m[1][0]) * k;
    const V3 t = dir(r, {m[0][3], m[1][3], m[2][3]});
    r.m[0][3] = -t.x; r.m[1][3] = -t.y; r.m[2][3] = -t.z;
    return r;
}
M34 euler(V3 r, V3 t, V3 s) {
    const float cx = std::cos(r.x), sx = std::sin(r.x), cy = std::cos(r.y), sy = std::sin(r.y), cz = std::cos(r.z), sz = std::sin(r.z);
    M34 a;
    a.m[0][0] = cz * cy * s.x; a.m[0][1] = (cz * sy * sx - sz * cx) * s.y; a.m[0][2] = (cz * sy * cx + sz * sx) * s.z; a.m[0][3] = t.x;
    a.m[1][0] = sz * cy * s.x; a.m[1][1] = (sz * sy * sx + cz * cx) * s.y; a.m[1][2] = (sz * sy * cx - cz * sx) * s.z; a.m[1][3] = t.y;
    a.m[2][0] = -sy * s.x;     a.m[2][1] = cy * sx * s.y;                  a.m[2][2] = cy * cx * s.z;                  a.m[2][3] = t.z;
    return a;
}
M34 turn_to(V3 a, V3 b) {
    a = norm(a); b = norm(b);
    V3 v = cross(a, b);
    const float c = dot(a, b);
    M34 r;
    if (c < -0.9999f) {   // about face: turn about anything across it
        V3 k = norm(cross(a, std::fabs(a.x) < 0.8f ? V3{1, 0, 0} : V3{0, 0, 1}));
        const float q[3] = {k.x, k.y, k.z};
        for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) r.m[i][j] = 2 * q[i] * q[j] - (i == j);
        return r;
    }
    const float k = 1 / (1 + c);
    r.m[0][0] = v.x * v.x * k + c;   r.m[0][1] = v.x * v.y * k - v.z; r.m[0][2] = v.x * v.z * k + v.y;
    r.m[1][0] = v.x * v.y * k + v.z; r.m[1][1] = v.y * v.y * k + c;   r.m[1][2] = v.y * v.z * k - v.x;
    r.m[2][0] = v.x * v.z * k - v.y; r.m[2][1] = v.y * v.z * k + v.x; r.m[2][2] = v.z * v.z * k + c;
    return r;
}

// ---- Images
Image resize(const Image& in, int w, int h) {
    if (in.w == w && in.h == h) return in;
    Image o; o.w = w; o.h = h; o.rgba.assign((size_t)w * h * 4, 0);
    if (!in.ok()) return o;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        const float x0 = (float)x * in.w / w, x1 = (float)(x + 1) * in.w / w, y0 = (float)y * in.h / h, y1 = (float)(y + 1) * in.h / h;
        float s[4] = {}, tot = 0, col = 0;
        const bool shrink = x1 - x0 >= 1 && y1 - y0 >= 1;
        const float cx = (x0 + x1) / 2 - .5f, cy = (y0 + y1) / 2 - .5f;
        const int ax = shrink ? (int)x0 : (int)std::floor(cx), bx = shrink ? (int)std::ceil(x1) : ax + 2;
        const int ay = shrink ? (int)y0 : (int)std::floor(cy), by = shrink ? (int)std::ceil(y1) : ay + 2;
        for (int j = ay; j < by; j++) for (int i = ax; i < bx; i++) {
            const float wx = shrink ? std::min<float>(i + 1, x1) - std::max<float>(i, x0) : 1 - std::fabs(cx - i);
            const float wy = shrink ? std::min<float>(j + 1, y1) - std::max<float>(j, y0) : 1 - std::fabs(cy - j);
            if (wx <= 0 || wy <= 0) continue;
            const uint8_t* p = &in.rgba[((size_t)std::clamp(j, 0, in.h - 1) * in.w + std::clamp(i, 0, in.w - 1)) * 4];
            const float k = wx * wy, ka = k * (p[3] + 0.001f);
            for (int c = 0; c < 3; c++) s[c] += p[c] * ka;
            s[3] += p[3] * k; tot += k; col += ka;
        }
        uint8_t* q = &o.rgba[((size_t)y * w + x) * 4];
        for (int c = 0; c < 3; c++) q[c] = (uint8_t)std::clamp(s[c] / std::max(col, 1e-9f) + .5f, 0.f, 255.f);
        q[3] = (uint8_t)std::clamp(s[3] / std::max(tot, 1e-9f) + .5f, 0.f, 255.f);
    }
    return o;
}
static void c565(uint16_t v, uint8_t* o) { o[0] = (uint8_t)((v >> 11) * 255 / 31); o[1] = (uint8_t)((v >> 5 & 63) * 255 / 63); o[2] = (uint8_t)((v & 31) * 255 / 31); o[3] = 255; }
Image gx_decode(int fmt, const uint8_t* d, size_t n, int w, int h) {
    Image im; im.w = w; im.h = h; im.rgba.assign((size_t)w * h * 4, 0);
    size_t o = 0;
    auto put = [&](int x, int y, const uint8_t* c) { if (x < w && y < h) memcpy(&im.rgba[((size_t)y * w + x) * 4], c, 4); };
    if (fmt == GX_CMPR) {
        for (int ty = 0; ty < h; ty += 8) for (int tx = 0; tx < w; tx += 8) for (int q = 0; q < 4; q++, o += 8) {
            if (o + 8 > n) return im;
            const uint16_t a = rd16(d + o), b = rd16(d + o + 2);
            uint8_t c[4][4]; c565(a, c[0]); c565(b, c[1]);
            for (int k = 0; k < 3; k++) {
                c[2][k] = (uint8_t)(a > b ? (2 * c[0][k] + c[1][k]) / 3 : (c[0][k] + c[1][k]) / 2);
                c[3][k] = (uint8_t)(a > b ? (c[0][k] + 2 * c[1][k]) / 3 : c[2][k]);
            }
            c[2][3] = 255; c[3][3] = a > b ? 255 : 0;
            const uint32_t bits = rd32(d + o + 4);
            for (int i = 0; i < 16; i++) put(tx + (q & 1) * 4 + i % 4, ty + (q >> 1) * 4 + i / 4, c[bits >> (30 - 2 * i) & 3]);
        }
    } else if (fmt == GX_RGB565 || fmt == GX_RGB5A3 || fmt == GX_IA8) {
        for (int ty = 0; ty < h; ty += 4) for (int tx = 0; tx < w; tx += 4) for (int i = 0; i < 16; i++, o += 2) {
            if (o + 2 > n) return im;
            const uint16_t v = rd16(d + o); uint8_t c[4];
            if (fmt == GX_RGB565) c565(v, c);
            else if (fmt == GX_IA8) { c[0] = c[1] = c[2] = (uint8_t)v; c[3] = (uint8_t)(v >> 8); }
            else if (v & 0x8000) { c[0] = (uint8_t)((v >> 10 & 31) * 255 / 31); c[1] = (uint8_t)((v >> 5 & 31) * 255 / 31); c[2] = (uint8_t)((v & 31) * 255 / 31); c[3] = 255; }
            else { c[0] = (uint8_t)((v >> 8 & 15) * 17); c[1] = (uint8_t)((v >> 4 & 15) * 17); c[2] = (uint8_t)((v & 15) * 17); c[3] = (uint8_t)((v >> 12 & 7) * 255 / 7); }
            put(tx + i % 4, ty + i / 4, c);
        }
    } else if (fmt == GX_RGBA8) {
        for (int ty = 0; ty < h; ty += 4) for (int tx = 0; tx < w; tx += 4, o += 64) {
            if (o + 64 > n) return im;
            for (int i = 0; i < 16; i++) { const uint8_t c[4] = {d[o + 2 * i + 1], d[o + 32 + 2 * i], d[o + 33 + 2 * i], d[o + 2 * i]}; put(tx + i % 4, ty + i / 4, c); }
        }
    } else if (fmt == GX_I4 || fmt == GX_I8 || fmt == GX_IA4) {
        const int bh = fmt == GX_I4 ? 8 : 4;
        for (int ty = 0; ty < h; ty += bh) for (int tx = 0; tx < w; tx += 8) for (int i = 0; i < 8 * bh; i++) {
            if (o >= n) return im;
            uint8_t v = d[o], c[4];
            if (fmt == GX_I4) { v = (uint8_t)((i & 1 ? v & 15 : v >> 4) * 17); o += i & 1; } else o++;
            c[0] = c[1] = c[2] = fmt == GX_IA4 ? (uint8_t)((v & 15) * 17) : v; c[3] = fmt == GX_IA4 ? (uint8_t)((v >> 4) * 17) : 255;
            put(tx + i % 8, ty + i / 8, c);
        }
    }
    return im;
}
static uint16_t to565(const float* c) {
    auto q = [](float v, int m) { return (int)std::clamp(v * m / 255.f + .5f, 0.f, (float)m); };
    return (uint16_t)(q(c[0], 31) << 11 | q(c[1], 63) << 5 | q(c[2], 31));
}
static void block4(const uint8_t px[16][4], uint8_t* out) {
    bool holes = false; float mean[3] = {}; int n = 0;
    for (int i = 0; i < 16; i++) { if (px[i][3] < 128) { holes = true; continue; } for (int k = 0; k < 3; k++) mean[k] += px[i][k]; n++; }
    if (!n) { wr16(out, 0); wr16(out + 2, 0xFFFF); wr32(out + 4, 0xFFFFFFFF); return; }
    for (float& m : mean) m /= n;
    float cov[6] = {};
    for (int i = 0; i < 16; i++) if (px[i][3] >= 128) {
        const float r = px[i][0] - mean[0], g = px[i][1] - mean[1], b = px[i][2] - mean[2];
        cov[0] += r * r; cov[1] += r * g; cov[2] += r * b; cov[3] += g * g; cov[4] += g * b; cov[5] += b * b;
    }
    float ax[3] = {1, 1, 1};
    for (int it = 0; it < 6; it++) {
        const float x = cov[0] * ax[0] + cov[1] * ax[1] + cov[2] * ax[2], y = cov[1] * ax[0] + cov[3] * ax[1] + cov[4] * ax[2], z = cov[2] * ax[0] + cov[4] * ax[1] + cov[5] * ax[2];
        const float l = std::max({std::fabs(x), std::fabs(y), std::fabs(z)});
        if (l < 1e-6f) break;
        ax[0] = x / l; ax[1] = y / l; ax[2] = z / l;
    }
    const float al = std::sqrt(ax[0] * ax[0] + ax[1] * ax[1] + ax[2] * ax[2]);
    for (float& a : ax) a /= al;
    float lo = 1e9f, hi = -1e9f;
    for (int i = 0; i < 16; i++) if (px[i][3] >= 128) {
        const float t = (px[i][0] - mean[0]) * ax[0] + (px[i][1] - mean[1]) * ax[1] + (px[i][2] - mean[2]) * ax[2];
        lo = std::min(lo, t); hi = std::max(hi, t);
    }
    const float in = (hi - lo) / 32; hi -= in; lo += in;
    float c0[3], c1[3];
    for (int k = 0; k < 3; k++) { c0[k] = mean[k] + ax[k] * hi; c1[k] = mean[k] + ax[k] * lo; }
    uint16_t a = to565(c0), b = to565(c1);
    if (holes ? a > b : a < b) std::swap(a, b);
    uint8_t c[4][4]; c565(a, c[0]); c565(b, c[1]);
    const bool four = a > b;
    for (int k = 0; k < 3; k++) { c[2][k] = (uint8_t)(four ? (2 * c[0][k] + c[1][k]) / 3 : (c[0][k] + c[1][k]) / 2); c[3][k] = (uint8_t)((c[0][k] + 2 * c[1][k]) / 3); }
    uint32_t bits = 0;
    for (int i = 0; i < 16; i++) {
        int best = 0, bd = 1 << 30;
        if (px[i][3] < 128) best = 3;
        else for (int j = 0; j < (four ? 4 : 3); j++) {
            int e = 0; for (int k = 0; k < 3; k++) { const int v = px[i][k] - c[j][k]; e += v * v; }
            if (e < bd) { bd = e; best = j; }
        }
        bits |= (uint32_t)best << (30 - 2 * i);
    }
    wr16(out, a); wr16(out + 2, b); wr32(out + 4, bits);
}
Bytes gx_encode(int fmt, const Image& im) {
    Bytes out;
    auto px = [&](int x, int y) { return &im.rgba[((size_t)std::min(y, im.h - 1) * im.w + std::min(x, im.w - 1)) * 4]; };
    if (fmt == GX_CMPR) {
        for (int ty = 0; ty < im.h; ty += 8) for (int tx = 0; tx < im.w; tx += 8) for (int q = 0; q < 4; q++) {
            uint8_t b[16][4], o[8];
            for (int i = 0; i < 16; i++) memcpy(b[i], px(tx + (q & 1) * 4 + i % 4, ty + (q >> 1) * 4 + i / 4), 4);
            block4(b, o); out.insert(out.end(), o, o + 8);
        }
    } else {
        for (int ty = 0; ty < im.h; ty += 4) for (int tx = 0; tx < im.w; tx += 4) for (int i = 0; i < 16; i++) {
            const uint8_t* p = px(tx + i % 4, ty + i / 4);
            const uint16_t v = p[3] >= 240 ? (uint16_t)(0x8000 | (p[0] >> 3) << 10 | (p[1] >> 3) << 5 | p[2] >> 3)
                                           : (uint16_t)((p[3] >> 5) << 12 | (p[0] >> 4) << 8 | (p[1] >> 4) << 4 | p[2] >> 4);
            out.push_back((uint8_t)(v >> 8)); out.push_back((uint8_t)v);
        }
    }
    return out;
}
Image decode(const Texture& t) { return t.raw.size() > 32 ? gx_decode(t.fmt, t.raw.data() + 32, t.raw.size() - 32, t.w, t.h) : Image{}; }
Texture encode(uint16_t id, const Image& im, int fmt, int mips, int wrap) {
    Texture t; t.id = id; t.fmt = fmt; t.w = im.w; t.h = im.h; t.raw.assign(32, 0);
    Image cur = im; int levels = 0;
    for (int i = 0; i < mips && cur.w >= 8 && cur.h >= 8; i++, levels++) {
        const Bytes b = gx_encode(fmt, cur); t.raw.insert(t.raw.end(), b.begin(), b.end());
        cur = resize(cur, cur.w / 2, cur.h / 2);
    }
    pad(t.raw);
    wr32(&t.raw[0], (uint32_t)t.raw.size()); memcpy(&t.raw[4], "GTX1", 4);
    wr16(&t.raw[8], id); t.raw[10] = (uint8_t)fmt; t.raw[11] = 0xFF; wr16(&t.raw[12], (uint16_t)im.w); wr16(&t.raw[14], (uint16_t)im.h);
    t.raw[20] = (uint8_t)(wrap << 6 | wrap << 4); t.raw[21] = levels > 1 ? (uint8_t)(0xB0 | (levels - 1)) : 0;   // how it repeats; its smaller sizes
    return t;
}
bool read_gtx(const uint8_t* p, size_t n, Texture* t) {
    if (n < 32 || memcmp(p + 4, "GTX1", 4)) return false;
    const uint32_t sz = rd32(p);
    if (sz < 32 || sz > n) return false;
    t->id = rd16(p + 8); t->fmt = p[10]; t->w = rd16(p + 12); t->h = rd16(p + 14); t->raw.assign(p, p + sz);
    return t->w > 0 && t->h > 0;
}

// ---- Containers
bool read_pack(const Bytes& b, size_t at, Pack* o) {
    if (at + 8 > b.size()) return false;
    const uint32_t size = rd32(&b[at]), n = rd32(&b[at + 4]);
    if (size < 8 || at + size > b.size() || n > 4096 || 8 + (uint64_t)n * 4 > size) return false;
    o->bytes.assign(b.begin() + at, b.begin() + at + size); o->at.resize(n); o->size.assign(n, 0);
    std::set<uint32_t> s{size};
    for (uint32_t i = 0; i < n; i++) { o->at[i] = rd32(&o->bytes[8 + i * 4]); if (o->at[i] > size) return false; if (o->at[i]) s.insert(o->at[i]); }
    for (uint32_t i = 0; i < n; i++) if (o->at[i] && o->at[i] < size) o->size[i] = *s.upper_bound(o->at[i]) - o->at[i];
    return true;
}
Bytes make_pack(const std::vector<Bytes>& p) {
    Bytes o(up32(8 + p.size() * 4), 0);
    for (size_t i = 0; i < p.size(); i++) if (!p[i].empty()) {
        pad(o); wr32(&o[8 + i * 4], (uint32_t)o.size()); o.insert(o.end(), p[i].begin(), p[i].end());
    }
    pad(o); wr32(&o[0], (uint32_t)o.size()); wr32(&o[4], (uint32_t)p.size());
    return o;
}

// ---- Models
static bool fail(std::string* w, const std::string& s) { if (w) *w = s; return false; }

bool read_model(const Bytes& b, Model* m, std::string* why) {
    if (b.size() < 32) return fail(why, "the model is missing");
    memcpy(m->head, &b[0], 32); m->game = rd32(&b[4]) < 0x100 ? 1 : 2;
    const bool one = m->game == 1; const size_t cnt_at = one ? 20 : 36, off_at = one ? 24 : 40, len_at = one ? 32 : 48;
    const uint32_t n = rd32(&b[8]);
    if (n == 0 || n > 250 || 32 + n * 96 > b.size()) return fail(why, "the model's bones can't be read");
    m->bones.resize(n);
    for (uint32_t i = 0; i < n; i++) {
        Bone& q = m->bones[i]; const uint8_t* r = &b[32 + i * 96];
        memcpy(q.raw, r, 96); q.pos = rdv(r); q.rot = rdv(r + 16); q.rest = euler(q.rot, q.pos);
    }
    const bool tm = b[16] != 0;   // whether each corner also names its matrices
    const size_t vs = tm ? 10 : 8;
    std::map<std::string, int> mats;
    for (uint32_t i = 0; i < n; i++) {
        const uint8_t* r = m->bones[i].raw;
        const int nd = rd16(r + 48), np = rd16(r + 56), nn = rd16(r + 64), nt = rd16(r + 80);
        const uint32_t od = rd32(r + 52), op = rd32(r + 60), on = rd32(r + 68), ot = rd32(r + 84);
        const int nc = rd16(r + 72); const uint32_t oc = rd32(r + 76);
        const float ps = 1.f / (float)(1 << (r[58] >> 4)), ts = 1.f / (float)(2 << (r[82] >> 4));
        const bool pf = r[59] == 0 && r[58] == 2, nf = r[66] == 0x0C, tf = r[82] == 0x10;   // as floats
        int own[5] = {(int)i, r[92], r[93], r[94], r[95]};
        std::map<std::tuple<int, int, int, int, int>, int> made;
        for (int k = 0; k < nd; k++) {
            const size_t e = od + (size_t)k * 64;
            if (e + 64 > b.size()) return fail(why, "a part of the model lies outside the file");
            const std::string key((const char*)&b[e], cnt_at);
            auto it = mats.find(key);
            if (it == mats.end()) {
                Material t; memcpy(t.raw, &b[e], cnt_at); t.tex = rd16(&b[e + (one ? 4 : 12)]); t.two_sided = b[e] & (one ? 0x80 : 2); t.shiny = one ? rdf(&b[e + 12]) > 0 : (b[e] & 1) != 0; t.see_through = false; { const uint8_t* g = &b[e + (one ? 12 : 28)]; if (t.shiny) { t.shine = rdf(g); t.sharp = rdf(g + 4); } }
                it = mats.emplace(key, (int)m->mats.size()).first; m->mats.push_back(t);
            }
            for (int l = 0; l < 2; l++) {
                int left = rd16(&b[e + cnt_at + l * 2]); if (!left) continue;
                size_t j = rd32(&b[e + off_at + l * 4]); const size_t end = j + rd32(&b[e + len_at + l * 4]);
                if (end > b.size()) return fail(why, "a list of triangles lies outside the file");
                while (left-- > 0 && j + 3 <= end && b[j] & 0x80) {
                    const int op_ = b[j] & 0xF8, cnt = rd16(&b[j + 1]); j += 3;
                    if (j + cnt * vs > end) return fail(why, "a list of triangles is cut short");
                    std::vector<int> v;
                    for (int c = 0; c < cnt; c++, j += vs) {
                        const uint8_t* q = &b[j]; const int mi = tm ? q[0] / 3 : 0; const uint8_t* x = q + (tm ? 2 : 0);
                        const int pi = rd16(x), ni = rd16(x + 2), ci = rd16(x + 4), ti = rd16(x + 6);
                        if (mi > 4 || own[mi] >= (int)n || pi >= np || ni >= nn || ti >= nt || ci >= std::max(nc, 1)) return fail(why, "a corner of the model points outside it");
                        auto f = made.find({mi, pi, ni, ti, ci});
                        if (f == made.end()) {
                            Vertex w; w.bone = own[mi]; const M34& rest = m->bones[w.bone].rest;
                            const uint8_t *p = &b[op + pi * (pf ? 16 : 8)], *nr = &b[on + ni * (nf ? 12 : r[66] == 0x48 ? 8 : 6)], *uv = &b[ot + ti * (tf ? 8 : 4)];
                            w.p = point(rest, pf ? rdv(p) : V3{(float)(int16_t)rd16(p), (float)(int16_t)rd16(p + 2), (float)(int16_t)rd16(p + 4)} * ps);
                            w.n = norm(dir(rest, nf ? rdv(nr) : V3{(float)(int16_t)rd16(nr), (float)(int16_t)rd16(nr + 2), (float)(int16_t)rd16(nr + 4)}));
                            w.u = tf ? rdf(uv) : (float)(int16_t)rd16(uv) * ts; w.v = tf ? rdf(uv + 4) : (float)(int16_t)rd16(uv + 2) * ts;
                            if (nc && oc + ci * 4 + 4 <= b.size()) w.colour = rd32(&b[oc + ci * 4]);
                            f = made.emplace(std::make_tuple(mi, pi, ni, ti, ci), (int)m->verts.size()).first; m->verts.push_back(w);
                        }
                        v.push_back(f->second);
                    }
                    auto tri = [&](int p, int q, int s) { if (l) std::swap(q, s); /* the second list goes the other way round */ if (v[p] != v[q] && v[q] != v[s] && v[p] != v[s]) m->tris.push_back({{v[p], v[q], v[s]}, it->second}); };
                    if (op_ == 0x98) for (int c = 0; c + 2 < cnt; c++) c & 1 ? tri(c + 1, c, c + 2) : tri(c, c + 1, c + 2);
                    else if (op_ == 0xA0) for (int c = 1; c + 1 < cnt; c++) tri(0, c, c + 1);
                    else if (op_ == 0x90) for (int c = 0; c + 2 < cnt; c += 3) tri(c, c + 1, c + 2);
                    else if (op_ == 0x80) for (int c = 0; c + 3 < cnt; c += 4) { tri(c, c + 1, c + 2); tri(c, c + 2, c + 3); }
                }
            }
        }
    }
    return true;
}

static bool read_anim(const uint8_t* b, size_t n, Anim* a) {
    if (n < 40) return false;
    a->frames = rd16(b + 6); a->fps = 30;
    if (!rd16(b + 4) || rd16(b + 4) > 300 || rd16(b) == 0) return false;
    std::function<bool(uint32_t, int, int)> node = [&](uint32_t o, int parent, int depth) {
        while (o) {
            if (o + 32 > n || depth > 64 || a->tracks.size() > 500) return false;
            const uint8_t* w = b + o; Track t; t.bone = rd16(w) == 0xFFFF ? -1 : rd16(w); t.parent = parent;
            const int cnt[3] = {rd16(w + 4), rd16(w + 6), rd16(w + 8)};
            for (int k = 0; k < 3; k++) {
                const uint32_t at = rd32(w + 12 + k * 4); const size_t sz = k == 2 ? 16 : 40;
                if (cnt[k] && at + (uint64_t)cnt[k] * sz > n) return false;
                auto& d = k == 0 ? t.move : k == 1 ? t.turn : t.scale;
                for (int i = 0; i < cnt[k]; i++) {
                    const uint8_t* q = b + at + i * sz; Key y; y.t = rd16(q); y.v = rdv(q + 4);
                    if (k < 2) { y.in = rdv(q + 16); y.out = rdv(q + 28); }
                    d.push_back(y);
                }
            }
            const int me = (int)a->tracks.size(); a->tracks.push_back(t);
            const uint32_t child = rd32(w + 24), next = rd32(w + 28);
            if (child && !node(child, me, depth + 1)) return false;
            o = next;
        }
        return true;
    };
    return node(8, -1, 0) && !a->tracks.empty();
}

bool read_creature(const Bytes& f, Creature* c, std::string* why, bool with_anims) {
    *c = {}; c->file = f;
    Pack all, tx;
    if (!read_pack(f, 0, &all) || all.at.size() < 2 || !all.at[0] || !all.at[1]) return fail(why, "this isn't one of the game's creature or character files");
    if (!read_pack(f, all.at[0], &tx)) return fail(why, "this isn't one of the game's creature or character files");
    for (size_t i = 0; i < tx.at.size(); i++) { Texture t; if (tx.at[i] && read_gtx(&tx.bytes[tx.at[i]], tx.bytes.size() - tx.at[i], &t)) c->tex.push_back(t); }
    return read_body(Bytes(f.begin() + all.at[1], f.end()), c, why, with_anims);
}
bool read_body(const Bytes& f, Creature* c, std::string* why, bool with_anims) {
    c->model = {}; c->anims.clear();
    Pack an;
    if (!read_pack(f, 0, &an) || an.at.empty() || !an.at[0]) return fail(why, "this isn't one of the game's creature or character files");
    if (!read_model(Bytes(an.bytes.begin() + an.at[0], an.bytes.begin() + an.at[0] + an.size[0]), &c->model, why)) return false;
    // Part 2 is what happens when (sounds, effects); the animations are around it.
    for (size_t i = 1; i < an.at.size(); i++) if (an.at[i]) {
        if (i == 2 && c->model.game == 2) continue;
        Anim a; a.number = (int)i;
        if (!read_anim(&an.bytes[an.at[i]], an.bytes.size() - an.at[i], &a)) continue;
        if (c->anims.empty()) for (const Track& t : a.tracks) if (t.bone >= 0 && t.bone < (int)c->model.bones.size()) {
            int p = t.parent; while (p >= 0 && a.tracks[p].bone < 0) p = a.tracks[p].parent;
            c->model.bones[t.bone].parent = p < 0 ? -1 : a.tracks[p].bone;
        }
        c->anims.push_back(std::move(a));
        if (!with_anims) break;
    }
    return true;
}

V3 at(const Key* k, size_t n, float t, bool smooth) {
    if (!n) return {};
    size_t i = 0; while (i + 1 < n && k[i + 1].t <= t) i++;
    if (i + 1 >= n || t <= k[i].t) return k[i].v;
    const float s = (t - k[i].t) / (k[i + 1].t - k[i].t);
    if (!smooth) return k[i].v + (k[i + 1].v - k[i].v) * s;
    const float s2 = s * s, s3 = s2 * s;
    return k[i].v * (2 * s3 - 3 * s2 + 1) + k[i].out * (s3 - 2 * s2 + s) + k[i + 1].v * (3 * s2 - 2 * s3) + k[i + 1].in * (s3 - s2);
}
std::vector<M34> pose(const Creature& c, const Anim& a, float f) {
    std::vector<M34> r(c.model.bones.size()), w(a.tracks.size());
    for (size_t i = 0; i < r.size(); i++) r[i] = c.model.bones[i].rest;
    for (size_t i = 0; i < a.tracks.size(); i++) {
        const Track& t = a.tracks[i];
        const V3 s = t.scale.empty() ? V3{1, 1, 1} : at(t.scale.data(), t.scale.size(), f, false);
        w[i] = euler(at(t.turn.data(), t.turn.size(), f, true), at(t.move.data(), t.move.size(), f, true), s);
        if (t.parent >= 0) w[i] = mul(w[t.parent], w[i]);
        if (t.bone >= 0 && t.bone < (int)r.size()) r[t.bone] = w[i];
    }
    return r;
}

Material plain_material(int game, uint16_t tex, bool two_sided, bool see_through) {
    static const uint8_t base[40] = {0, 0x65, 0, 0, 0x20, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
                                     0xFF, 0xFF, 0xFF, 0xFF, 0, 0, 0, 0, 0x40, 0x80, 0, 0, 0, 0, 0, 0};
    static const uint8_t first[20] = {0x43, 0x28, 0, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0, 0, 0, 0, 0x40, 0x80, 0, 0};
    Material m; m.tex = tex; m.two_sided = two_sided; m.see_through = see_through;
    if (game == 1) { memcpy(m.raw, first, 20); if (two_sided) m.raw[0] |= 0x80; wr16(m.raw + 4, tex); return m; }
    memcpy(m.raw, base, 40); m.raw[0] = (uint8_t)(two_sided ? 2 : 0);
    wr16(m.raw + 12, tex);
    return m;
}

Bytes write_model(const Model& m, std::string* why, Limits* got) {
    const int nb = (int)m.bones.size(); const bool one = m.game == 1;
    const int cnt_at = one ? 20 : 36, off_at = one ? 24 : 40, len_at = one ? 32 : 48;
    // Which bone draws each triangle: it can use its own corners and those of four others.
    std::vector<Vertex> verts = m.verts;
    std::vector<std::vector<int>> of(nb);
    std::vector<std::vector<int>> link(nb);
    auto fits = [&](int owner, const Triangle& t, bool add) {
        std::vector<int> l = link[owner];
        for (int v : t.v) { const int b = verts[v].bone; if (b != owner && std::find(l.begin(), l.end(), b) == l.end()) l.push_back(b); }
        if (l.size() > 4) return false;
        if (add) link[owner] = l;
        return true;
    };
    for (size_t i = 0; i < m.tris.size(); i++) {
        const Triangle& t = m.tris[i];
        int c[3]; for (int k = 0; k < 3; k++) { c[k] = verts[t.v[k]].bone; if (c[k] < 0 || c[k] >= nb) { fail(why, "a corner isn't on any bone"); return {}; } }
        int order[3] = {c[1] == c[2] ? c[1] : c[0], c[0], c[2]}; if (order[1] == order[0]) order[1] = c[1];
        int own = -1; for (int o : order) if (own < 0 && fits(o, t, false)) own = o;
        if (own < 0) {   // no room left: this triangle's corners all go with one bone
            own = c[0]; Triangle n = t;
            for (int k = 0; k < 3; k++) { Vertex v = verts[t.v[k]]; v.bone = own; n.v[k] = (int)verts.size(); verts.push_back(v); }
            const_cast<Model&>(m).tris[i] = n;
        }
        fits(own, m.tris[i], true); of[own].push_back((int)i);
    }
    Bytes o(up32(32 + nb * 96), 0);
    memcpy(&o[0], m.head, 32); wr32(&o[8], (uint32_t)nb); o[16] = 1;
    int corners = 0;
    for (int b = 0; b < nb; b++) {
        uint8_t r[96]; memcpy(r, m.bones[b].raw, 96); memset(r + 48, 0, 40);
        for (int k = 0; k < 4; k++) r[92 + k] = k < (int)link[b].size() ? (uint8_t)link[b][k] : 0xFF;
        // Corners, each in the space of its own bone at rest.
        std::map<std::tuple<int, int, int, int>, int> pi, ni; std::map<std::pair<int, int>, int> ti;
        std::map<uint32_t, int> ci; std::vector<uint32_t> col; std::vector<V3> pos; std::vector<std::array<int, 3>> nrm; std::vector<std::pair<int, int>> uv;
        float big = 1;
        std::vector<M34> inv(5); auto slot = [&](int bone) { if (bone == b) return 0; return (int)(std::find(link[b].begin(), link[b].end(), bone) - link[b].begin()) + 1; };
        inv[0] = inverse(m.bones[b].rest); for (size_t k = 0; k < link[b].size(); k++) inv[k + 1] = inverse(m.bones[link[b][k]].rest);
        for (int t : of[b]) for (int v : m.tris[t].v) { const V3 p = point(inv[slot(verts[v].bone)], verts[v].p); big = std::max({big, std::fabs(p.x), std::fabs(p.y), std::fabs(p.z)}); }
        int sh = 12; while (sh > 0 && big * (float)(1 << sh) > 32000) sh--;
        if (big > 32000) { fail(why, "the model is too big"); return {}; }
        std::map<int, std::vector<int>> bymat; for (int t : of[b]) bymat[m.tris[t].mat].push_back(t);
        struct L { int mat; Bytes list; int n; };
        std::vector<L> lists;
        for (auto& [mat, ts] : bymat) {
            L l; l.mat = mat; l.n = 0;
            // Strips, greedily: corners that match in every way are shared.
            std::vector<std::array<uint32_t, 5>> cn;   // slot, position, normal, texture
            std::map<std::array<uint32_t, 5>, int> cid; std::vector<std::array<int, 3>> f;
            for (int t : ts) {
                std::array<int, 3> g;
                for (int k = 0; k < 3; k++) {
                    const Vertex& v = verts[m.tris[t].v[k]]; const int s = slot(v.bone);
                    const V3 p = point(inv[s], v.p), n = norm(dir(inv[s], v.n)); const float q = (float)(1 << sh);
                    const std::tuple<int, int, int, int> pk{s, (int)std::lround(p.x * q), (int)std::lround(p.y * q), (int)std::lround(p.z * q)};
                    auto a = pi.emplace(pk, (int)pos.size()); if (a.second) pos.push_back({(float)std::get<1>(pk), (float)std::get<2>(pk), (float)std::get<3>(pk)});
                    const std::tuple<int, int, int, int> nk{0, (int)std::lround(n.x * 16383), (int)std::lround(n.y * 16383), (int)std::lround(n.z * 16383)};
                    auto d = ni.emplace(nk, (int)nrm.size()); if (d.second) nrm.push_back({std::get<1>(nk), std::get<2>(nk), std::get<3>(nk)});
                    const std::pair<int, int> uk{std::clamp((int)std::lround(v.u * 512), -32768, 32767), std::clamp((int)std::lround(v.v * 512), -32768, 32767)};
                    auto e = ti.emplace(uk, (int)uv.size()); if (e.second) uv.push_back(uk);
                    auto cc = ci.emplace(v.colour, (int)col.size()); if (cc.second) col.push_back(v.colour);
                    const std::array<uint32_t, 5> key{(uint32_t)s, (uint32_t)a.first->second, (uint32_t)d.first->second, (uint32_t)e.first->second, (uint32_t)cc.first->second};
                    auto h = cid.emplace(key, (int)cn.size()); if (h.second) cn.push_back(key);
                    g[k] = h.first->second;
                }
                if (g[0] != g[1] && g[1] != g[2] && g[0] != g[2]) f.push_back(g);
            }
            std::map<std::pair<int, int>, std::vector<int>> edge;
            for (size_t i = 0; i < f.size(); i++) for (int k = 0; k < 3; k++) edge[{f[i][k], f[i][(k + 1) % 3]}].push_back((int)i);
            std::vector<char> used(f.size(), 0);
            for (size_t i = 0; i < f.size(); i++) if (!used[i]) {
                std::vector<int> best; std::vector<int> bt;
                for (int k = 0; k < 3; k++) {
                    std::vector<int> s{f[i][k], f[i][(k + 1) % 3], f[i][(k + 2) % 3]}, tt{(int)i}; std::vector<char> u = used; u[i] = 1;
                    while (s.size() < 1000) {
                        const int a = s[s.size() - 2], c = s[s.size() - 1]; const bool odd = s.size() & 1;   // which way round the next one is
                        const std::pair<int, int> e = odd ? std::make_pair(c, a) : std::make_pair(a, c);
                        int nx = -1; auto it = edge.find(e); if (it != edge.end()) for (int j : it->second) if (!u[j]) { nx = j; break; }
                        if (nx < 0) break;
                        int third = -1; for (int q = 0; q < 3; q++) if (f[nx][q] == e.first && f[nx][(q + 1) % 3] == e.second) third = f[nx][(q + 2) % 3];
                        if (third < 0) break;
                        u[nx] = 1; tt.push_back(nx); s.push_back(third);
                    }
                    if (s.size() > best.size()) { best = s; bt = tt; }
                }
                for (int j : bt) used[j] = 1;
                l.list.push_back(0x98); l.list.push_back((uint8_t)(best.size() >> 8)); l.list.push_back((uint8_t)best.size());
                for (int c : best) {
                    const auto& q = cn[c]; const uint8_t w[10] = {(uint8_t)(q[0] * 3), (uint8_t)((one ? 0 : 30) + q[0] * 3), (uint8_t)(q[1] >> 8), (uint8_t)q[1], (uint8_t)(q[2] >> 8), (uint8_t)q[2], (uint8_t)(q[4] >> 8), (uint8_t)q[4], (uint8_t)(q[3] >> 8), (uint8_t)q[3]};
                    l.list.insert(l.list.end(), w, w + 10); corners++;
                }
                l.n++;
            }
            pad(l.list); if (l.n) lists.push_back(std::move(l));
        }
        if (pos.size() > 65000 || nrm.size() > 65000 || uv.size() > 65000) { fail(why, "too much detail on one bone"); return {}; }
        if (!lists.empty()) {
            const size_t od = o.size(); o.resize(od + lists.size() * 64, 0);
            for (size_t i = 0; i < lists.size(); i++) {
                const size_t a = o.size(); o.insert(o.end(), lists[i].list.begin(), lists[i].list.end());
                uint8_t* e = &o[od + i * 64]; memcpy(e, m.mats[lists[i].mat].raw, cnt_at);
                wr16(e + cnt_at, (uint16_t)lists[i].n); wr32(e + off_at, (uint32_t)a); wr32(e + off_at + 4, (uint32_t)o.size()); wr32(e + len_at, (uint32_t)(o.size() - a));
            }
            auto put16 = [&](int v) { o.push_back((uint8_t)(v >> 8)); o.push_back((uint8_t)v); };
            wr16(r + 48, (uint16_t)lists.size()); wr32(r + 52, (uint32_t)od);
            wr16(r + 56, (uint16_t)pos.size()); wr16(r + 58, (uint16_t)(sh << 12 | 0x900)); wr32(r + 60, (uint32_t)o.size());
            for (const V3& p : pos) { put16((int)p.x); put16((int)p.y); put16((int)p.z); put16(1 << sh); } pad(o);
            wr16(r + 64, (uint16_t)nrm.size()); wr16(r + 66, one ? 0x4800 : 0x4600); wr32(r + 68, (uint32_t)o.size());
            for (const auto& n : nrm) { put16(n[0]); put16(n[1]); put16(n[2]); if (one) put16(0); } pad(o);
            wr16(r + 72, (uint16_t)col.size()); wr16(r + 74, 0); wr32(r + 76, (uint32_t)o.size()); for (uint32_t c : col) { put16((int)(c >> 16)); put16((int)(c & 0xFFFF)); } pad(o);
            wr16(r + 80, (uint16_t)uv.size()); wr16(r + 82, 0x8800); wr32(r + 84, (uint32_t)o.size());
            for (const auto& t : uv) { put16(t.first); put16(t.second); } pad(o);
        }
        memcpy(&o[32 + b * 96], r, 96);
    }
    wr32(&o[0], (uint32_t)o.size());
    if (got) { got->verts = corners; got->tris = (int)m.tris.size(); got->bytes = o.size(); }
    return o;
}

Bytes write_body(const Bytes& body, const Model& m, std::string* why, Limits* got) {
    Pack an;
    if (!read_pack(body, 0, &an) || an.at.empty() || !an.at[0]) { fail(why, "the skeleton's file can't be read"); return {}; }
    const Bytes model = write_model(m, why, got);
    if (model.empty()) return {};
    // The rest stays as it is, only further along.
    const uint32_t a = an.at[0], old = an.size[0]; const int64_t by = (int64_t)model.size() - old;
    Bytes b(an.bytes.begin(), an.bytes.begin() + a);
    b.insert(b.end(), model.begin(), model.end()); b.insert(b.end(), an.bytes.begin() + a + old, an.bytes.end());
    for (size_t i = 1; i < an.at.size(); i++) if (an.at[i] > a) wr32(&b[8 + i * 4], (uint32_t)(an.at[i] + by));
    wr32(&b[0], (uint32_t)b.size());
    return b;
}
Bytes write_creature(const Creature& rig, const Model& m, const std::vector<Texture>& tex, std::string* why, Limits* got) {
    Pack all;
    if (!read_pack(rig.file, 0, &all) || all.at.size() < 2) { fail(why, "the skeleton's file can't be read"); return {}; }
    const Bytes b = write_body(Bytes(rig.file.begin() + all.at[1], rig.file.end()), m, why, got);
    if (b.empty()) return {};
    std::vector<Bytes> tp; for (const Texture& t : tex) tp.push_back(t.raw);
    const Bytes tx = make_pack(tp);
    Bytes o(32, 0); wr32(&o[4], 2); wr32(&o[8], 32); wr32(&o[12], (uint32_t)(32 + tx.size()));
    o.insert(o.end(), tx.begin(), tx.end()); o.insert(o.end(), b.begin(), b.end()); pad(o); wr32(&o[0], (uint32_t)o.size());
    if (got) got->bytes = o.size();
    return o;
}

// ---- The data tables
static std::vector<Bytes> split(const Pack& p) {
    std::vector<Bytes> r(p.at.size());
    for (size_t i = 0; i < r.size(); i++) if (p.at[i]) r[i].assign(p.bytes.begin() + p.at[i], p.bytes.begin() + p.at[i] + p.size[i]);
    return r;
}
bool read_tables(const Bytes& f, Tables* t) {
    Pack all, c, e, x;
    if (!read_pack(f, 0, &all) || all.at.size() != 7) return false;
    t->parts = split(all);
    if (!read_pack(t->parts[2], 0, &c) || !read_pack(t->parts[3], 0, &e) || !read_pack(t->parts[6], 0, &x) || c.at.size() != 300 || e.at.size() != 300 || x.at.size() != 27) return false;
    t->cards = split(c); t->foes = split(e); t->text = split(x);
    return true;
}
Bytes write_tables(const Tables& t) {
    std::vector<Bytes> p = t.parts; p[2] = make_pack(t.cards); p[3] = make_pack(t.foes); p[6] = make_pack(t.text);
    // The file's own list is 64 bytes, padding and all.
    return make_pack(p);
}
bool read_strings(const Bytes& b, Strings* s) {
    if (b.size() < 8) return false;
    const int n = rd16(&b[0]); s->second = rd16(&b[2]); s->s.assign(n, {});
    if (4 + (size_t)n * 4 > b.size()) return false;
    for (int i = 0; i < n; i++) {
        const uint32_t o = rd32(&b[4 + i * 4]); if (!o) continue; if (o >= b.size()) return false;
        size_t e = o; while (e < b.size() && b[e]) e++;
        s->s[i].assign(b.begin() + o, b.begin() + e); s->s[i].push_back(0);
    }
    return true;
}
Bytes write_strings(const Strings& s) {
    Bytes o(4 + s.s.size() * 4, 0); wr16(&o[0], (uint16_t)s.s.size()); wr16(&o[2], s.second);
    for (size_t i = 0; i < s.s.size(); i++) if (!s.s[i].empty()) { wr32(&o[4 + i * 4], (uint32_t)o.size()); o.insert(o.end(), s.s[i].begin(), s.s[i].end()); }
    pad(o);
    return o;
}

// ---- The disc
Bytes slurp(const std::string& p) {
    Bytes b; FILE* f = fopen(p.c_str(), "rb"); if (!f) return b;
    uint8_t t[65536]; size_t n; while ((n = fread(t, 1, sizeof t, f)) > 0) b.insert(b.end(), t, t + n);
    fclose(f); return b;
}
bool spit(const std::string& p, const Bytes& b) {
    FILE* f = fopen(p.c_str(), "wb"); if (!f) return false;
    const bool ok = b.empty() || fwrite(b.data(), 1, b.size(), f) == b.size();
    return fclose(f) == 0 && ok;
}
static std::string low(std::string s) { for (char& c : s) if (c >= 'A' && c <= 'Z') c += 32; return s; }
bool Disc::open(const std::string& given, std::string* why) {
    files.clear(); root.clear(); read_at = nullptr; hold.reset();
    std::string path = given; std::error_code ec; namespace fs = std::filesystem;
    if (low(fs::path(path).filename().string()) == "main.dol") path = fs::path(path).parent_path().parent_path().string();
    Bytes boot, fst; uint32_t fo = 0;
    if (fs::is_directory(path, ec)) {
        root = path; boot = slurp(path + "/sys/boot.bin"); fst = slurp(path + "/sys/fst.bin");
        if (boot.size() < 0x440 || fst.size() < 12) return fail(why, "That folder isn't an extracted disc. It should have sys and files folders in it.");
    } else {
        FILE* f = fopen(path.c_str(), "rb"); if (!f) return fail(why, "That file can't be opened.");
        hold = std::shared_ptr<void>(f, [](void* p) { fclose((FILE*)p); });
        auto raw = [f](uint64_t o, uint8_t* p, uint32_t n) {
#ifdef _WIN32
            if (_fseeki64(f, (long long)o, SEEK_SET)) return false;
#else
            if (fseeko(f, (off_t)o, SEEK_SET)) return false;
#endif
            return fread(p, 1, n, f) == n;
        };
        Bytes h(0x8000); if (!raw(0, h.data(), 0x8000)) return fail(why, "That file is too small to be a disc image.");
        if (!memcmp(&h[0], "CISO", 4)) {
            const uint32_t bs = h[4] | h[5] << 8 | h[6] << 16 | (uint32_t)h[7] << 24; std::vector<int> map(0x8000 - 8, -1); int k = 0;
            if (!bs) return fail(why, "That CISO image is damaged.");
            for (size_t i = 0; i < map.size(); i++) if (h[8 + i] == 1) map[i] = k++;
            read_at = [raw, bs, map](uint64_t o, uint8_t* p, uint32_t n) {
                while (n) {
                    const uint64_t b = o / bs; const uint32_t off = (uint32_t)(o % bs), m = std::min(n, bs - off);
                    if (b >= map.size() || map[b] < 0) memset(p, 0, m); else if (!raw(0x8000 + (uint64_t)map[b] * bs + off, p, m)) return false;
                    o += m; p += m; n -= m;
                }
                return true;
            };
        } else read_at = raw;
        boot.resize(0x440); if (!read_at(0, boot.data(), 0x440)) return fail(why, "That image can't be read.");
        if (rd32(&boot[0x1C]) != 0xC2339F3D) return fail(why, "That isn't a GameCube disc image. RVZ, WIA and GCZ need converting to ISO first (Dolphin can do it).");
        fo = rd32(&boot[0x424]); const uint32_t fl = rd32(&boot[0x428]); if (fl < 12 || fl > 0x1000000) return fail(why, "That image's file list is damaged.");
        fst.resize(fl); if (!read_at(fo, fst.data(), fl)) return fail(why, "That image is cut short.");
    }
    id.assign((const char*)&boot[0], 6);
    const uint32_t n = rd32(&fst[8]); if ((uint64_t)n * 12 > fst.size()) return fail(why, "That disc's file list is damaged.");
    std::vector<std::pair<uint32_t, std::string>> st{{n, ""}};
    for (uint32_t i = 1; i < n; i++) {
        while (st.size() > 1 && i >= st.back().first) st.pop_back();
        const uint8_t* e = &fst[i * 12]; std::string nm;
        for (size_t k = (size_t)n * 12 + (rd32(e) & 0xFFFFFF); k < fst.size() && fst[k]; k++) nm.push_back((char)fst[k]);
        if (e[0]) st.push_back({rd32(e + 8), st.back().second + nm + "/"});
        else files.push_back({st.back().second + nm, rd32(e + 4), rd32(e + 8)});
    }
    return true;
}
bool Disc::has(const std::string& p) const { const std::string l = low(p); for (const File& f : files) if (low(f.path) == l) return true; return false; }
bool Disc::read(const std::string& p, Bytes* out) const {
    const std::string l = low(p);
    for (const File& f : files) if (low(f.path) == l) {
        if (!root.empty()) { *out = slurp(root + "/files/" + f.path); return !out->empty(); }
        out->resize(f.len); return !f.len || read_at(f.off, out->data(), f.len);
    }
    return false;
}
}  // namespace lk2
