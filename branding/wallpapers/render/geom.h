// Small vector maths, signed-distance primitives and a swept-tube primitive
// for the Zirah wallpaper renderer.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace wr {

constexpr float PI = 3.14159265358979f;

struct V3 {
    float x, y, z;
    V3() : x(0), y(0), z(0) {}
    constexpr V3(float a, float b, float c) : x(a), y(b), z(c) {}
    explicit constexpr V3(float a) : x(a), y(a), z(a) {}
};
inline V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 operator-(V3 a) { return {-a.x, -a.y, -a.z}; }
inline V3 operator*(V3 a, V3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
inline V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline V3 operator*(float s, V3 a) { return {a.x * s, a.y * s, a.z * s}; }
inline V3 operator/(V3 a, float s) { float r = 1.f / s; return a * r; }
inline V3 operator/(V3 a, V3 b) { return {a.x / b.x, a.y / b.y, a.z / b.z}; }
inline V3 &operator+=(V3 &a, V3 b) { a = a + b; return a; }
inline V3 &operator-=(V3 &a, V3 b) { a = a - b; return a; }
inline V3 &operator*=(V3 &a, V3 b) { a = a * b; return a; }
inline V3 &operator*=(V3 &a, float s) { a = a * s; return a; }
inline float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float length(V3 a) { return std::sqrt(dot(a, a)); }
inline V3 normalize(V3 a) { float l = length(a); return l > 1e-20f ? a / l : V3(0, 0, 1); }
inline V3 vmin(V3 a, V3 b) { return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)}; }
inline V3 vmax(V3 a, V3 b) { return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)}; }
inline V3 vabs(V3 a) { return {std::fabs(a.x), std::fabs(a.y), std::fabs(a.z)}; }
inline V3 vexp(V3 a) { return {std::exp(a.x), std::exp(a.y), std::exp(a.z)}; }
inline V3 vpow(V3 a, float e) { return {std::pow(std::max(a.x, 0.f), e), std::pow(std::max(a.y, 0.f), e), std::pow(std::max(a.z, 0.f), e)}; }
inline float mixf(float a, float b, float t) { return a + (b - a) * t; }
inline V3 mix(V3 a, V3 b, float t) { return a + (b - a) * t; }
inline float clampf(float x, float a, float b) { return x < a ? a : (x > b ? b : x); }
inline float saturate(float x) { return clampf(x, 0.f, 1.f); }
inline float sq(float x) { return x * x; }
inline float smoothstep(float a, float b, float x) { float t = saturate((x - a) / (b - a)); return t * t * (3 - 2 * t); }
inline float maxc(V3 a) { return std::max(a.x, std::max(a.y, a.z)); }
inline float minc(V3 a) { return std::min(a.x, std::min(a.y, a.z)); }
inline float luma(V3 c) { return 0.2126f * c.x + 0.7152f * c.y + 0.0722f * c.z; }
inline V3 reflect(V3 i, V3 n) { return i - n * (2 * dot(i, n)); }
inline float fract(float x) { return x - std::floor(x); }

// sRGB hex colour -> linear RGB
inline float srgbToLin(float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); }
inline V3 hex(uint32_t h) {
    return {srgbToLin(((h >> 16) & 255) / 255.f), srgbToLin(((h >> 8) & 255) / 255.f), srgbToLin((h & 255) / 255.f)};
}

// Orthonormal basis around n (Duff et al. 2017)
inline void onb(V3 n, V3 &t, V3 &b) {
    float s = n.z >= 0 ? 1.f : -1.f;
    float a = -1.f / (s + n.z);
    float bb = n.x * n.y * a;
    t = {1 + s * n.x * n.x * a, s * bb, -s * n.x};
    b = {bb, s + n.y * n.y * a, -n.y};
}

// Rows-based 3x3 matrix
struct M3 {
    V3 a{1, 0, 0}, b{0, 1, 0}, c{0, 0, 1};
    V3 operator*(V3 v) const { return {dot(a, v), dot(b, v), dot(c, v)}; }
    M3 T() const { M3 m; m.a = {a.x, b.x, c.x}; m.b = {a.y, b.y, c.y}; m.c = {a.z, b.z, c.z}; return m; }
};
inline M3 operator*(const M3 &m, const M3 &n) {
    M3 nt = n.T(), r;
    r.a = {dot(m.a, nt.a), dot(m.a, nt.b), dot(m.a, nt.c)};
    r.b = {dot(m.b, nt.a), dot(m.b, nt.b), dot(m.b, nt.c)};
    r.c = {dot(m.c, nt.a), dot(m.c, nt.b), dot(m.c, nt.c)};
    return r;
}
inline M3 rotAxis(V3 axis, float deg) {
    V3 u = normalize(axis);
    float a = deg * PI / 180.f, c = std::cos(a), s = std::sin(a), t = 1 - c;
    M3 m;
    m.a = {t * u.x * u.x + c, t * u.x * u.y - s * u.z, t * u.x * u.z + s * u.y};
    m.b = {t * u.x * u.y + s * u.z, t * u.y * u.y + c, t * u.y * u.z - s * u.x};
    m.c = {t * u.x * u.z - s * u.y, t * u.y * u.z + s * u.x, t * u.z * u.z + c};
    return m;
}
// World->local rotation for an object rotated by Euler angles (degrees, applied X then Y then Z)
inline M3 eulerInv(float rx, float ry, float rz) {
    M3 r = rotAxis({0, 0, 1}, rz) * rotAxis({0, 1, 0}, ry) * rotAxis({1, 0, 0}, rx);
    return r.T();
}

// ---------------------------------------------------------------- SDFs
inline float sdSphere(V3 p, float r) { return length(p) - r; }
inline float sdRoundBox(V3 p, V3 b, float r) {
    V3 q = vabs(p) - b + V3(r);
    return length(vmax(q, V3(0))) + std::min(maxc(q), 0.f) - r;
}
inline float sdTorus(V3 p, float R, float r) {
    float qx = std::sqrt(p.x * p.x + p.z * p.z) - R;
    return std::sqrt(qx * qx + p.y * p.y) - r;
}
inline float sdCapsule(V3 p, V3 a, V3 b, float r) {
    V3 pa = p - a, ba = b - a;
    float h = saturate(dot(pa, ba) / dot(ba, ba));
    return length(pa - ba * h) - r;
}
inline float sdEllipsoid(V3 p, V3 r) {
    float k0 = length(p / r), k1 = length(p / (r * r));
    return k1 > 0 ? k0 * (k0 - 1) / k1 : -std::min(r.x, std::min(r.y, r.z));
}
inline float sdRoundCyl(V3 p, float ra, float rb, float h) {
    float dx = std::sqrt(p.x * p.x + p.z * p.z) - ra + rb, dy = std::fabs(p.y) - h + rb;
    return std::min(std::max(dx, dy), 0.f) + std::sqrt(sq(std::max(dx, 0.f)) + sq(std::max(dy, 0.f))) - rb;
}
inline float sdRoundRect2(float x, float y, float w, float h, float r) {
    r = std::min(r, std::min(w, h));
    float qx = std::fabs(x) - w + r, qy = std::fabs(y) - h + r;
    return std::sqrt(sq(std::max(qx, 0.f)) + sq(std::max(qy, 0.f))) + std::min(std::max(qx, qy), 0.f) - r;
}
// cone with rounded ends (radius r1 at a, r2 at b); exact (Inigo Quilez)
inline float sdRoundCone(V3 p, V3 a, V3 b, float r1, float r2) {
    V3 ba = b - a;
    float l2 = dot(ba, ba), rr = r1 - r2, a2 = l2 - rr * rr, il2 = 1.f / l2;
    V3 pa = p - a;
    float y = dot(pa, ba), z = y - l2;
    V3 xv = pa * l2 - ba * y;
    float x2 = dot(xv, xv), y2 = y * y * l2, z2 = z * z * l2;
    float k = (rr > 0 ? 1.f : -1.f) * rr * rr * x2;
    if ((z > 0 ? 1.f : -1.f) * a2 * z2 > k) return std::sqrt(x2 + z2) * il2 - r2;
    if ((y > 0 ? 1.f : -1.f) * a2 * y2 < k) return std::sqrt(x2 + y2) * il2 - r1;
    return (std::sqrt(x2 * a2 * il2) + y * rr) * il2 - r1;
}
inline float smin(float a, float b, float k) {
    if (k <= 0) return std::min(a, b);
    float h = std::max(k - std::fabs(a - b), 0.f) / k;
    return std::min(a, b) - h * h * k * 0.25f;
}
inline float smax(float a, float b, float k) { return -smin(-a, -b, k); }
// Extrude a 2D distance (in-plane) with a half thickness, rounding the rim.
inline float extrudeRound(float d2, float z, float th) {
    float dz = std::fabs(z) - th;
    float ex = std::max(d2 + th, 0.f), ez = std::max(dz, 0.f);
    return std::sqrt(ex * ex + ez * ez) + std::min(std::max(d2 + th, dz), 0.f) - th;
}

// ---------------------------------------------------------------- swept tube
// A tube or flat ribbon swept along a smooth curve (Catmull-Rom through
// control points). The cross-section is a rounded rectangle whose half
// width, half thickness, corner radius and twist vary along the curve.
struct Sweep {
    struct Profile {
        std::function<float(float)> width, thick, round, twist; // twist in radians
    };
    std::vector<V3> P, T, U, Vv; // position, tangent, cross-section axes
    std::vector<float> W, H, R, E; // half width, half thickness, corner, extent
    std::vector<float> IL;          // 1 / squared segment length
    std::vector<V3> DU;             // derivative of U per index (Hermite)
    struct Chunk { int i0, i1; V3 c; float rad; };
    std::vector<Chunk> chunks;
    V3 bc; float br = 0;

    static V3 catmull(V3 p0, V3 p1, V3 p2, V3 p3, float t) {
        // centripetal Catmull-Rom
        auto tj = [](float ti, V3 a, V3 b) { return ti + std::sqrt(std::max(length(b - a), 1e-5f)); };
        float t0 = 0, t1 = tj(t0, p0, p1), t2 = tj(t1, p1, p2), t3 = tj(t2, p2, p3);
        float tt = mixf(t1, t2, t);
        V3 a1 = p0 * ((t1 - tt) / (t1 - t0)) + p1 * ((tt - t0) / (t1 - t0));
        V3 a2 = p1 * ((t2 - tt) / (t2 - t1)) + p2 * ((tt - t1) / (t2 - t1));
        V3 a3 = p2 * ((t3 - tt) / (t3 - t2)) + p3 * ((tt - t2) / (t3 - t2));
        V3 b1 = a1 * ((t2 - tt) / (t2 - t0)) + a2 * ((tt - t0) / (t2 - t0));
        V3 b2 = a2 * ((t3 - tt) / (t3 - t1)) + a3 * ((tt - t1) / (t3 - t1));
        return b1 * ((t2 - tt) / (t2 - t1)) + b2 * ((tt - t1) / (t2 - t1));
    }

    // ctrl: control points (curve passes through all but the first and last,
    // which only steer the ends). up: initial cross-section "width" direction hint.
    // fixedUp: the width axis follows `up` projected off the tangent (curled ribbons)
    bool fixedUp = false;
    void build(const std::vector<V3> &ctrl, V3 up, const Profile &pf, int samples = 600, bool closed = false) {
        std::vector<V3> dense;
        int n = (int)ctrl.size();
        int segs = closed ? n : n - 3;
        int per = 64;
        for (int s = 0; s < segs; ++s) {
            V3 p0 = ctrl[(s) % n], p1 = ctrl[(s + 1) % n], p2 = ctrl[(s + 2) % n], p3 = ctrl[(s + 3) % n];
            for (int k = 0; k < per; ++k) dense.push_back(catmull(p0, p1, p2, p3, k / (float)per));
        }
        if (!closed) dense.push_back(ctrl[n - 2]); else dense.push_back(dense[0]);
        // arc-length resample
        std::vector<float> acc(dense.size(), 0.f);
        for (size_t i = 1; i < dense.size(); ++i) acc[i] = acc[i - 1] + length(dense[i] - dense[i - 1]);
        float total = acc.back();
        P.clear();
        size_t j = 0;
        for (int i = 0; i <= samples; ++i) {
            float s = total * i / samples;
            while (j + 1 < dense.size() - 1 && acc[j + 1] < s) ++j;
            float f = (s - acc[j]) / std::max(acc[j + 1] - acc[j], 1e-9f);
            P.push_back(mix(dense[j], dense[j + 1], saturate(f)));
        }
        int m = (int)P.size();
        T.resize(m);
        for (int i = 0; i < m; ++i) {
            V3 a = P[std::max(i - 1, 0)], b = P[std::min(i + 1, m - 1)];
            if (closed && (i == 0 || i == m - 1)) { a = P[m - 2]; b = P[1]; }
            T[i] = normalize(b - a);
        }
        // rotation minimising frames (double reflection)
        std::vector<V3> N(m);
        V3 n0 = up - T[0] * dot(up, T[0]);
        N[0] = normalize(n0);
        for (int i = 0; i + 1 < m; ++i) {
            V3 v1 = P[i + 1] - P[i];
            float c1 = dot(v1, v1);
            if (c1 < 1e-12f) { N[i + 1] = N[i]; continue; }
            V3 rL = N[i] - v1 * (2 / c1 * dot(v1, N[i]));
            V3 tL = T[i] - v1 * (2 / c1 * dot(v1, T[i]));
            V3 v2 = T[i + 1] - tL;
            float c2 = dot(v2, v2);
            N[i + 1] = c2 < 1e-12f ? rL : rL - v2 * (2 / c2 * dot(v2, rL));
            N[i + 1] = normalize(N[i + 1] - T[i + 1] * dot(N[i + 1], T[i + 1]));
        }
        if (fixedUp)
            for (int i = 0; i < m; ++i) N[i] = normalize(up - T[i] * dot(up, T[i]));
        IL.resize(m);
        for (int i = 0; i + 1 < m; ++i) IL[i] = 1.f / std::max(dot(P[i + 1] - P[i], P[i + 1] - P[i]), 1e-12f);
        U.resize(m); Vv.resize(m); W.resize(m); H.resize(m); R.resize(m); E.resize(m);
        for (int i = 0; i < m; ++i) {
            float s = i / float(m - 1);
            float tw = pf.twist ? pf.twist(s) : 0.f;
            V3 B = cross(T[i], N[i]);
            U[i] = N[i] * std::cos(tw) + B * std::sin(tw);
            Vv[i] = cross(T[i], U[i]);
            W[i] = std::max(pf.width(s), 1e-4f);
            H[i] = std::max(pf.thick(s), 1e-4f);
            R[i] = std::min(pf.round ? pf.round(s) : 0.f, std::min(W[i], H[i]));
            E[i] = std::sqrt(W[i] * W[i] + H[i] * H[i]);
        }
        DU.resize(m);
        for (int i = 0; i < m; ++i) DU[i] = (U[std::min(i + 1, m - 1)] - U[std::max(i - 1, 0)]) * ((i == 0 || i == m - 1) ? 1.f : 0.5f);
        chunks.clear();
        const int CH = 12;
        V3 lo(1e9f), hi(-1e9f);
        for (int i0 = 0; i0 < m - 1; i0 += CH) {
            int i1 = std::min(i0 + CH, m - 1);
            V3 c(0);
            for (int i = i0; i <= i1; ++i) c += P[i];
            c = c / float(i1 - i0 + 1);
            float rad = 0;
            for (int i = i0; i <= i1; ++i) rad = std::max(rad, length(P[i] - c) + E[i]);
            chunks.push_back({i0, i1, c, rad});
            lo = vmin(lo, c - V3(rad)); hi = vmax(hi, c + V3(rad));
        }
        bc = (lo + hi) * 0.5f;
        br = 0;
        for (auto &ch : chunks) br = std::max(br, length(ch.c - bc) + ch.rad);
    }

    // Uniform grid: each cell lists the segments that can be closer than
    // `reach` to any point in it; elsewhere a safe lower bound is returned.
    V3 glo, ghi;
    float gcell = 0, greach = 0;
    int gx = 0, gy = 0, gz = 0;
    std::vector<int> gstart, gidx;
    void buildGrid(int res = 128, float reach = 0.22f) {
        int m = (int)P.size();
        V3 lo(1e9f), hi(-1e9f);
        for (int i = 0; i < m; ++i) { lo = vmin(lo, P[i] - V3(E[i])); hi = vmax(hi, P[i] + V3(E[i])); }
        lo = lo - V3(reach); hi = hi + V3(reach);
        gcell = maxc(hi - lo) / res;
        gx = int((hi.x - lo.x) / gcell) + 1; gy = int((hi.y - lo.y) / gcell) + 1; gz = int((hi.z - lo.z) / gcell) + 1;
        glo = lo; ghi = lo + V3(gx * gcell, gy * gcell, gz * gcell);
        greach = reach;
        float hd = gcell * 0.8661f;
        std::vector<std::vector<int>> lists((size_t)gx * gy * gz);
        for (int i = 0; i + 1 < m; ++i) {
            float e = std::max(E[i], E[i + 1]) + reach + hd + 0.05f * length(P[i + 1] - P[i]);
            V3 a = P[i], b = P[i + 1];
            V3 l = vmin(a, b) - V3(e), h = vmax(a, b) + V3(e);
            int x0 = std::max(0, int((l.x - glo.x) / gcell)), x1 = std::min(gx - 1, int((h.x - glo.x) / gcell));
            int y0 = std::max(0, int((l.y - glo.y) / gcell)), y1 = std::min(gy - 1, int((h.y - glo.y) / gcell));
            int z0 = std::max(0, int((l.z - glo.z) / gcell)), z1 = std::min(gz - 1, int((h.z - glo.z) / gcell));
            for (int z = z0; z <= z1; ++z)
                for (int y = y0; y <= y1; ++y)
                    for (int x = x0; x <= x1; ++x) {
                        V3 c = glo + V3((x + 0.5f) * gcell, (y + 0.5f) * gcell, (z + 0.5f) * gcell);
                        V3 pa = c - a, ba = b - a;
                        float t = saturate(dot(pa, ba) / dot(ba, ba));
                        if (length(pa - ba * t) <= e) lists[((size_t)z * gy + y) * gx + x].push_back(i);
                    }
        }
        gstart.assign(lists.size() + 1, 0);
        for (size_t c = 0; c < lists.size(); ++c) gstart[c + 1] = gstart[c] + (int)lists[c].size();
        gidx.resize(gstart.back());
        for (size_t c = 0; c < lists.size(); ++c) std::copy(lists[c].begin(), lists[c].end(), gidx.begin() + gstart[c]);
        // lower bound of the distance from anywhere in an empty cell to the tube
        glb.assign(lists.size(), reach);
        for (int z = 0; z < gz; ++z)
            for (int y = 0; y < gy; ++y)
                for (int x = 0; x < gx; ++x) {
                    size_t ci = ((size_t)z * gy + y) * gx + x;
                    if (!lists[ci].empty()) continue;
                    V3 c = glo + V3((x + 0.5f) * gcell, (y + 0.5f) * gcell, (z + 0.5f) * gcell);
                    float best = 1e9f;
                    for (const Chunk &ch : chunks) {
                        if (length(c - ch.c) - ch.rad >= best) continue;
                        for (int i = ch.i0; i < ch.i1; ++i) {
                            V3 pa = c - P[i], ba = P[i + 1] - P[i];
                            float t = saturate(dot(pa, ba) / dot(ba, ba));
                            best = std::min(best, length(pa - ba * t) - std::max(E[i], E[i + 1]));
                        }
                    }
                    glb[ci] = std::max(reach, best - hd);
                }
    }
    std::vector<float> glb;

    // Distance to the piece of tube around segment i. The axis is a cubic
    // Hermite curve through P[i], P[i+1] with tangents T, so the surface is
    // C1-smooth (no facets in reflections); the closest point comes from two
    // Newton steps started at the chord projection.
    float segDist(int i, V3 p, float best) const {
        V3 a = P[i], b = P[i + 1], ab = b - a, pa = p - a;
        float hu = dot(pa, ab) * IL[i];
        if ((hu < -0.6f && i > 0) || (hu > 1.6f && i + 2 < (int)P.size())) return best;
        float s = saturate(hu);
        V3 q0 = pa - ab * s;
        float L = std::sqrt(1.f / IL[i]);
        float e = std::max(E[i], E[i + 1]) + 0.05f * L;
        if (dot(q0, q0) > sq(best + e)) return best;
        V3 m0 = T[i] * L, m1 = T[i + 1] * L;
        auto curve = [&](float t, V3 &C, V3 &dC, V3 &ddC) {
            float t2 = t * t, t3 = t2 * t;
            C = a * (2 * t3 - 3 * t2 + 1) + m0 * (t3 - 2 * t2 + t) + b * (-2 * t3 + 3 * t2) + m1 * (t3 - t2);
            dC = a * (6 * t2 - 6 * t) + m0 * (3 * t2 - 4 * t + 1) + b * (-6 * t2 + 6 * t) + m1 * (3 * t2 - 2 * t);
            ddC = a * (12 * t - 6) + m0 * (6 * t - 4) + b * (-12 * t + 6) + m1 * (6 * t - 2);
        };
        V3 C, dC, ddC;
        for (int it = 0; it < 2; ++it) {
            curve(s, C, dC, ddC);
            V3 r = C - p;
            float f = dot(r, dC), fp = dot(dC, dC) + dot(r, ddC);
            if (fp <= 1e-12f) break;
            s = saturate(s - f / fp);
        }
        curve(s, C, dC, ddC);
        V3 t = normalize(dC);
        float s2 = s * s, s3 = s2 * s;
        V3 u = U[i] * (2 * s3 - 3 * s2 + 1) + DU[i] * (s3 - 2 * s2 + s) + U[i + 1] * (-2 * s3 + 3 * s2) + DU[i + 1] * (s3 - s2);
        u = normalize(u - t * dot(u, t));
        V3 v = cross(t, u);
        V3 q = p - C;
        float x = dot(q, u), y = dot(q, v);
        float d2 = sdRoundRect2(x, y, mixf(W[i], W[i + 1], s), mixf(H[i], H[i + 1], s), mixf(R[i], R[i + 1], s));
        float d = d2;
        if (s <= 0.f || s >= 1.f) {
            float z = dot(q, t);
            d = std::sqrt(sq(std::max(d2, 0.f)) + z * z) + std::min(d2, 0.f);
        }
        return std::min(best, d);
    }

    float eval(V3 p) const {
        if (gcell > 0) {
            V3 dlo = glo - p, dhi = p - ghi;
            V3 o = vmax(vmax(dlo, dhi), V3(0));
            if (o.x > 0 || o.y > 0 || o.z > 0) {
                float lb = length(o) + greach;
                float cb = 1e9f;
                for (const Chunk &ch : chunks) cb = std::min(cb, length(p - ch.c) - ch.rad);
                return std::max(lb, cb);
            }
            int x = std::min(gx - 1, int((p.x - glo.x) / gcell)), y = std::min(gy - 1, int((p.y - glo.y) / gcell)),
                z = std::min(gz - 1, int((p.z - glo.z) / gcell));
            size_t c = ((size_t)z * gy + y) * gx + x;
            if (gstart[c] == gstart[c + 1]) return glb[c];
            float best = greach;
            for (int k = gstart[c]; k < gstart[c + 1]; ++k) best = segDist(gidx[k], p, best);
            return best;
        }
        float best = 1e9f;
        for (const Chunk &ch : chunks) {
            if (length(p - ch.c) - ch.rad > best) continue;
            for (int i = ch.i0; i < ch.i1; ++i) {
                V3 a = P[i], ab = P[i + 1] - a, pa = p - a;
                float h = saturate(dot(pa, ab) / dot(ab, ab));
                V3 q = pa - ab * h;
                float qq = dot(q, q), e = std::max(E[i], E[i + 1]);
                if (best < 1e8f && qq > sq(best + e)) continue;
                V3 t = normalize(mix(T[i], T[i + 1], h));
                V3 u = mix(U[i], U[i + 1], h);
                u = normalize(u - t * dot(u, t));
                V3 v = cross(t, u);
                V3 qf = p - (a + ab * h); // unclamped offset matters only at the ends
                float x = dot(q, u), y = dot(q, v);
                float d2 = sdRoundRect2(x, y, mixf(W[i], W[i + 1], h), mixf(H[i], H[i + 1], h), mixf(R[i], R[i + 1], h));
                float d = d2;
                if (h <= 0.f || h >= 1.f) {
                    float z = dot(qf, normalize(ab));
                    d = std::sqrt(sq(std::max(d2, 0.f)) + z * z) + std::min(d2, 0.f);
                }
                best = std::min(best, d);
            }
        }
        return best;
    }
};

} // namespace wr
