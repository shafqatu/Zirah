#include "renderer.h"
#include <chrono>
#include <cstdio>
#include <thread>

namespace wr {

static inline uint32_t pcgHash(uint32_t v) {
    uint32_t s = v * 747796405u + 2891336453u;
    uint32_t w = ((s >> ((s >> 28u) + 4u)) ^ s) * 277803737u;
    return (w >> 22u) ^ w;
}
static inline float hashF(uint32_t v) { return (pcgHash(v) >> 8) * (1.f / 16777216.f); }

static void parallelFor(int n, int threads, const std::function<void(int)> &fn) {
    std::atomic<int> next{0};
    std::vector<std::thread> pool;
    for (int t = 0; t < threads; ++t)
        pool.emplace_back([&]() {
            for (;;) {
                int i = next.fetch_add(1);
                if (i >= n) break;
                fn(i);
            }
        });
    for (auto &th : pool) th.join();
}

static float fresnel(float ci, float etai, float etat) {
    ci = saturate(ci);
    float st = etai / etat * std::sqrt(std::max(0.f, 1 - ci * ci));
    if (st >= 1) return 1.f;
    float ct = std::sqrt(std::max(0.f, 1 - st * st));
    float rs = (etat * ci - etai * ct) / (etat * ci + etai * ct);
    float rp = (etai * ci - etat * ct) / (etai * ci + etat * ct);
    return 0.5f * (rs * rs + rp * rp);
}
// n faces against i
static bool refractDir(V3 i, V3 n, float eta, V3 &t) {
    float c = -dot(i, n);
    float k = 1 - eta * eta * (1 - c * c);
    if (k < 0) return false;
    t = normalize(i * eta + n * (eta * c - std::sqrt(k)));
    return true;
}

// Smooth spectral weights; lam 0 = red end, 1 = blue end. Each channel integrates to 1.
V3 wavelengthWeight(float lam) {
    static V3 norm = [] {
        V3 s(0);
        for (int i = 0; i < 2000; ++i) {
            float l = (i + 0.5f) / 2000.f;
            s += V3(std::exp(-sq((l - 0.16f) / 0.17f)), std::exp(-sq((l - 0.5f) / 0.16f)), std::exp(-sq((l - 0.84f) / 0.17f)));
        }
        return s / 2000.f;
    }();
    V3 w(std::exp(-sq((lam - 0.16f) / 0.17f)), std::exp(-sq((lam - 0.5f) / 0.16f)), std::exp(-sq((lam - 0.84f) / 0.17f)));
    return w / norm;
}

Renderer::Renderer(const Scene &s, const RenderOpts &o) : S(s), O(o) {
    W = o.width; H = o.height;
    if (O.threads <= 0) O.threads = std::max(1u, std::thread::hardware_concurrency());
    cf = normalize(S.camTarget - S.camPos);
    cr = normalize(cross(cf, S.camUp));
    cu = cross(cr, cf);
    tanHalf = std::tan(S.fov * PI / 360.f);
    aspect = W / float(H);
    pixCone = 2 * tanHalf / H;
    focus = S.focusDist > 0 ? S.focusDist : length(S.camTarget - S.camPos);
    for (auto &m : S.mats) if (m.type == MType::Dielectric && m.dispersion > 0) anyDispersion = true;
}

// ------------------------------------------------------------------ geometry
float Renderer::sceneD(V3 p, int &id, bool exact) const {
    float best = 1e30f;
    id = -1;
    for (size_t i = 0; i < S.objs.size(); ++i) {
        const Obj &o = S.objs[i];
        float bs = length(p - o.bc) - o.br;
        if (bs >= best) continue;
        float d = (bs > o.margin && !exact) ? bs : o.f(p);
        if (d < best) { best = d; id = (int)i; }
    }
    return best;
}

bool Renderer::march(V3 o, V3 d, float tmax, float &t, int &id, float cone) const {
    t = 0;
    for (int i = 0; i < 500; ++i) {
        V3 p = o + d * t;
        float dist = sceneD(p, id);
        float eps = std::max(S.epsBase, t * cone);
        if (dist < eps && id >= 0) return true;
        t += dist;
        if (t > tmax || id < 0) return false;
    }
    return false;
}

bool Renderer::marchInside(int id, V3 o, V3 d, float &t) const {
    const auto &f = S.objs[id].f;
    float tmax = 2.2f * S.objs[id].br;
    t = 0;
    for (int i = 0; i < 400; ++i) {
        float dist = -f(o + d * t);
        if (dist < S.epsBase) return true;
        t += std::max(dist, S.epsBase * 0.5f);
        if (t > tmax) return false;
    }
    return true;
}

// Newton steps onto the surface: scaled (under-estimating) SDFs need several,
// otherwise a ray "entering" a solid can start just outside it.
V3 Renderer::project(int id, V3 p, V3 n) const {
    const auto &f = S.objs[id].f;
    for (int k = 0; k < 6; ++k) {
        float d = f(p);
        if (std::fabs(d) < S.epsBase * 0.05f) break;
        p = p - n * d;
    }
    return p;
}

V3 Renderer::normal(int id, V3 p) const {
    const auto &f = S.objs[id].f;
    const float h = S.normalEps;
    const V3 k1(1, -1, -1), k2(-1, -1, 1), k3(-1, 1, -1), k4(1, 1, 1);
    return normalize(k1 * f(p + k1 * h) + k2 * f(p + k2 * h) + k3 * f(p + k3 * h) + k4 * f(p + k4 * h));
}

float Renderer::backdropT(V3 o, V3 d) const {
    if (!S.backdrop) return -1;
    float dn = dot(d, S.bdNormal);
    if (dn >= -1e-6f) return -1;
    float t = dot(S.bdPoint - o, S.bdNormal) / dn;
    return t > 0 ? t : -1;
}

V3 Renderer::shadow(V3 p, const Light &L) const {
    float k = 1.f / std::max(std::tan(L.angle), 1e-3f);
    float res = 1, t = S.epsBase * 8;
    int id;
    for (int i = 0; i < 160; ++i) {
        float h = sceneD(p + L.dir * t, id, true);
        if (id < 0) break;
        if (h < S.epsBase) {
            const Material &m = S.mats[S.objs[id].mat];
            if (m.type == MType::Dielectric && !L.caustics) return m.shadowTint;
            return V3(0);
        }
        // classic penumbra estimate; the "improved" variant breaks on SDFs that
        // under-estimate distance (it draws thin false shadow lines)
        res = std::min(res, k * h / std::max(t, 1e-5f));
        t += std::max(h, 0.0015f * t);
        if (t > S.tMax) break;
    }
    res = saturate(res);
    return V3(res * res * (3 - 2 * res));
}

float Renderer::ao(V3 p, V3 n) const {
    float occ = 0, sca = 1;
    int id;
    for (int i = 0; i < 6; ++i) {
        float h = S.aoDist * (0.02f + 0.98f * i / 5.f);
        float d = sceneD(p + n * h, id, true);
        occ += std::max(h - d, 0.f) * sca;
        sca *= 0.8f;
    }
    return saturate(1.f - S.aoStrength * occ / S.aoDist);
}

V3 Renderer::ambientAt(V3 n) const {
    const float A0 = PI, A1 = 2 * PI / 3, A2 = PI / 4;
    V3 e = sh[0] * (0.282095f * A0) + sh[1] * (0.488603f * n.y * A1) + sh[2] * (0.488603f * n.z * A1) +
           sh[3] * (0.488603f * n.x * A1) + sh[4] * (1.092548f * n.x * n.y * A2) + sh[5] * (1.092548f * n.y * n.z * A2) +
           sh[6] * (0.315392f * (3 * n.z * n.z - 1) * A2) + sh[7] * (1.092548f * n.x * n.z * A2) +
           sh[8] * (0.546274f * (n.x * n.x - n.y * n.y) * A2);
    return vmax(e / PI, V3(0));
}

V3 Renderer::causticAt(V3 p) const {
    if (caus.empty()) return V3(0);
    V3 q = p - S.bdPoint;
    float u = (dot(q, S.bdU) - cu0) / ccell - 0.5f, v = (dot(q, S.bdV) - cv0) / ccell - 0.5f;
    int x0 = (int)std::floor(u), y0 = (int)std::floor(v);
    float fx = u - x0, fy = v - y0;
    auto at = [&](int x, int y) { return (x < 0 || y < 0 || x >= cw || y >= ch) ? V3(0) : caus[(size_t)y * cw + x]; };
    return mix(mix(at(x0, y0), at(x0 + 1, y0), fx), mix(at(x0, y0 + 1), at(x0 + 1, y0 + 1), fx), fy);
}

V3 Renderer::volAt(V3 p) const {
    if (vol.empty()) return V3(0);
    V3 g = (p - vlo) / vcell - V3(0.5f);
    int x0 = (int)std::floor(g.x), y0 = (int)std::floor(g.y), z0 = (int)std::floor(g.z);
    float fx = g.x - x0, fy = g.y - y0, fz = g.z - z0;
    auto at = [&](int x, int y, int z) {
        return (x < 0 || y < 0 || z < 0 || x >= vx || y >= vy || z >= vz) ? V3(0) : vol[((size_t)z * vy + y) * vx + x];
    };
    V3 a = mix(mix(at(x0, y0, z0), at(x0 + 1, y0, z0), fx), mix(at(x0, y0 + 1, z0), at(x0 + 1, y0 + 1, z0), fx), fy);
    V3 b = mix(mix(at(x0, y0, z0 + 1), at(x0 + 1, y0, z0 + 1), fx), mix(at(x0, y0 + 1, z0 + 1), at(x0 + 1, y0 + 1, z0 + 1), fx), fy);
    return mix(a, b, fz);
}

V3 Renderer::roughNormal(V3 n, float r, PathCtx &pc) const {
    float u1 = std::max(pc.next(), 1e-7f), u2 = pc.next();
    float th = std::min(r * std::sqrt(-2.f * std::log(u1)), 1.2f);
    float ph = 2 * PI * u2;
    V3 t, b;
    onb(n, t, b);
    return normalize(n * std::cos(th) + (t * std::cos(ph) + b * std::sin(ph)) * std::sin(th));
}

// ------------------------------------------------------------------ shading
V3 Renderer::shadeDiffuse(V3 p, V3 n, V3 alb, bool caustic) {
    V3 c(0);
    V3 po = p + n * (S.epsBase * 6);
    for (const Light &L : S.lights) {
        float ndl = dot(n, L.dir);
        if (ndl <= 0) continue;
        if (L.direct <= 0) continue;
        float k = ndl * L.direct;
        if (L.mask) { k *= L.mask(p); if (k <= 1e-5f) continue; }
        c += alb * L.col * k * shadow(po, L);
    }
    c += alb * ambientAt(n) * (S.ambient * ao(po, n));
    if (caustic) c += alb * causticAt(p) * (S.causticScale / PI);
    return c;
}

V3 Renderer::radiance(V3 o, V3 d, int depth, PathCtx &pc, float cone) {
    float tb = backdropT(o, d);
    float tmax = tb > 0 ? tb : S.tMax;
    float t;
    int id;
    if (!march(o, d, tmax, t, id, cone)) {
        if (tb > 0) {
            V3 p = o + d * tb;
            V3 alb = S.bdAlbedo ? S.bdAlbedo(p) : V3(0.8f);
            V3 c = shadeDiffuse(p, S.bdNormal, alb, true);
            if (S.bdEmit) c += S.bdEmit(p);
            if (S.bdGloss > 0 && depth < S.maxDepth) {
                V3 n = S.bdRough > 0 ? roughNormal(S.bdNormal, S.bdRough, pc) : S.bdNormal;
                V3 r = reflect(d, n);
                if (dot(r, S.bdNormal) <= 0) r = reflect(d, S.bdNormal);
                float F = S.bdGloss * (0.04f + 0.96f * std::pow(1 - saturate(-dot(d, S.bdNormal)), 5.f));
                c = c * (1 - F) + radiance(p + S.bdNormal * (S.epsBase * 6), r, depth + 2, pc, 0) * F;
            }
            if (S.fog) c = S.fog(c, p);
            return c;
        }
        return S.env(d, 0.f);
    }
    V3 p = o + d * t;
    V3 n = normal(id, p);
    p = project(id, p, n);
    const Material &m = S.mats[S.objs[id].mat];
    V3 c;
    if (m.type == MType::Diffuse) {
        c = shadeDiffuse(p, n, m.albedoFn ? m.albedoFn(p) : m.albedo, false) + (m.emitFn ? m.emitFn(p) : m.emit);
        V3 mir = m.mirrorFn ? m.mirrorFn(p) : m.mirror;
        if (maxc(mir) > 0 && depth < S.maxDepth) {
            if (dot(d, n) > 0) n = -n;
            V3 r = reflect(d, n);
            float f = std::pow(1 - saturate(-dot(d, n)), 5.f);
            V3 R = mir + (V3(1) - mir) * f;
            c = c * (V3(1) - R) + radiance(p + n * (S.epsBase * 6), r, depth + 1, pc, 0) * R;
        }
    }
    else c = shadeDielectric(id, m, p, d, n, depth, pc);
    if (S.fog) c = S.fog(c, p);
    return c;
}

V3 Renderer::shadeDielectric(int id, const Material &m, V3 p, V3 d, V3 n, int depth, PathCtx &pc) {
    if (dot(d, n) > 0) n = -n;
    float ior = m.ior;
    if (m.dispersion > 0) { ior += m.dispersion * (pc.lam - 0.5f); pc.disp = true; }
    if (depth >= S.maxDepth) return S.env(reflect(d, n), m.rough);
    V3 mn = m.rough > 0 ? roughNormal(n, m.rough, pc) : n;
    float ci = -dot(d, mn);
    if (ci <= 0) { mn = n; ci = -dot(d, n); }
    float F = fresnel(ci, 1.f, ior);
    const float e = S.epsBase * 4;
    bool doR = true, doT = true;
    float wR = F, wT = 1 - F;
    if (depth >= S.splitDepth) {
        if (pc.next() < F) { doT = false; wR = 1; } else { doR = false; wT = 1; }
    }
    V3 res(0);
    if (doR && wR > 0) {
        V3 r = reflect(d, mn);
        if (dot(r, n) <= 0) r = reflect(d, n);
        res += radiance(p + n * e, r, depth + 1, pc, 0) * (wR * m.specMul);
    }
    if (doT && wT > 0) {
        V3 td;
        if (refractDir(d, mn, 1.f / ior, td)) res += inside(id, m, p - n * e, td, ior, depth, pc) * wT;
    }
    return res;
}

V3 Renderer::inside(int id, const Material &m, V3 p, V3 d, float ior, int depth, PathCtx &pc) {
    V3 thr(1), res(0);
    V3 sigt = m.absorb + m.scatter;
    bool vol = maxc(m.scatter) > 0;
    const float e = S.epsBase * 4;
    for (int b = 0; b < S.maxInternal; ++b) {
        float len;
        marchInside(id, p, d, len);
        V3 q = p + d * len;
        if (vol) res += thr * volInscatter(p, d, len, m, pc);
        thr = thr * vexp(-sigt * len);
        if (maxc(thr) < 0.002f) break;
        V3 n2 = normal(id, q);
        V3 mn = m.rough > 0 ? roughNormal(n2, m.rough, pc) : n2;
        float c = dot(d, mn);
        if (c <= 0) { mn = n2; c = dot(d, n2); }
        float F = fresnel(c, ior, 1.f);
        if (F < 1.f) {
            V3 od;
            if (refractDir(d, -mn, ior, od)) {
                int nd = depth + 1 + b;
                V3 Lo = (b < 2 && nd < S.maxDepth) ? radiance(q + n2 * e, od, nd, pc, 0) : S.env(od, m.rough);
                res += thr * Lo * (1 - F);
            }
        }
        thr = thr * F;
        if (maxc(thr) < 0.002f) break;
        V3 rd = reflect(d, mn);
        if (dot(rd, n2) >= 0) rd = reflect(d, n2);
        d = rd;
        p = q - n2 * e;
    }
    return res;
}

V3 Renderer::volInscatter(V3 p, V3 d, float len, const Material &m, PathCtx &pc) const {
    float cell = vol.empty() ? std::max(len / 8.f, 1e-3f) : vcell;
    int n = std::max(2, std::min(64, int(len / (cell * 0.75f))));
    float ds = len / n, off = pc.next();
    V3 sigt = m.absorb + m.scatter, acc(0);
    for (int i = 0; i < n; ++i) {
        float s = (i + off) * ds;
        V3 x = p + d * s;
        acc += vexp(-sigt * s) * (volAt(x) * S.volScale + (m.glowFn ? m.glowFn(x) : m.glowAmbient));
    }
    return acc * m.scatter * ds;
}

// ------------------------------------------------------------------ photons
void Renderer::photonPass() {
    // spherical harmonics of the environment for ambient light
    for (auto &c : sh) c = V3(0);
    const int NS = 20000;
    for (int i = 0; i < NS; ++i) {
        float z = 1 - 2 * (i + 0.5f) / NS, r = std::sqrt(std::max(0.f, 1 - z * z));
        float ph = i * 2.39996323f;
        V3 d(r * std::cos(ph), r * std::sin(ph), z);
        V3 c = (S.ambientEnv ? S.ambientEnv(d) : S.env(d, 0.1f)) * (4 * PI / NS);
        float Y[9] = {0.282095f, 0.488603f * d.y, 0.488603f * d.z, 0.488603f * d.x, 1.092548f * d.x * d.y,
                      1.092548f * d.y * d.z, 0.315392f * (3 * d.z * d.z - 1), 1.092548f * d.x * d.z, 0.546274f * (d.x * d.x - d.y * d.y)};
        for (int k = 0; k < 9; ++k) sh[k] += c * Y[k];
    }

    long N = (long)(S.photons * O.photonScale);
    std::vector<int> casters;
    for (size_t i = 0; i < S.objs.size(); ++i)
        if (S.mats[S.objs[i].mat].type == MType::Dielectric) casters.push_back((int)i);
    std::vector<const Light *> lights;
    for (auto &L : S.lights) if (L.caustics) lights.push_back(&L);
    if (N <= 0 || casters.empty() || lights.empty()) return;

    // caster bounding sphere
    V3 lo(1e9f), hi(-1e9f);
    for (int i : casters) { lo = vmin(lo, S.objs[i].bc - V3(S.objs[i].br)); hi = vmax(hi, S.objs[i].bc + V3(S.objs[i].br)); }
    V3 C = (lo + hi) * 0.5f;
    float R = 0;
    for (int i : casters) R = std::max(R, length(S.objs[i].bc - C) + S.objs[i].br);

    // caustic grid
    bool doCaus = S.backdrop;
    if (doCaus) {
        float u0, u1, v0, v1;
        if (S.causticRegion[0] != 0 || S.causticRegion[1] != 0) {
            u0 = S.causticRegion[0]; u1 = S.causticRegion[1]; v0 = S.causticRegion[2]; v1 = S.causticRegion[3];
        } else {
            u0 = v0 = 1e9f; u1 = v1 = -1e9f;
            for (int j = 0; j <= 12; ++j)
                for (int i = 0; i <= 12; ++i) {
                    float sx = (i / 12.f * 2 - 1) * aspect * tanHalf + S.shiftX * tanHalf;
                    float sy = (1 - j / 12.f * 2) * tanHalf + S.shiftY * tanHalf;
                    V3 d = normalize(cf + cr * sx + cu * sy);
                    float t = backdropT(S.camPos, d);
                    if (t < 0) continue;
                    t = std::min(t, S.tMax);
                    V3 q = S.camPos + d * t - S.bdPoint;
                    float u = dot(q, S.bdU), v = dot(q, S.bdV);
                    u0 = std::min(u0, u); u1 = std::max(u1, u); v0 = std::min(v0, v); v1 = std::max(v1, v);
                }
            float mu = (u1 - u0) * 0.06f, mv = (v1 - v0) * 0.06f;
            u0 -= mu; u1 += mu; v0 -= mv; v1 += mv;
        }
        int res = std::max(64, int(S.causticRes * O.causticResScale));
        ccell = std::max(u1 - u0, v1 - v0) / res;
        cw = int((u1 - u0) / ccell) + 1; ch = int((v1 - v0) / ccell) + 1;
        cu0 = u0; cv0 = v0;
    }
    // volume grid around scattering objects
    bool doVol = false;
    if (S.volRes > 0) {
        V3 vl(1e9f), vh(-1e9f);
        for (int i : casters)
            if (maxc(S.mats[S.objs[i].mat].scatter) > 0) {
                vl = vmin(vl, S.objs[i].bc - V3(S.objs[i].br)); vh = vmax(vh, S.objs[i].bc + V3(S.objs[i].br));
                doVol = true;
            }
        if (doVol) {
            vcell = maxc(vh - vl) / S.volRes;
            vlo = vl - V3(vcell);
            vx = int((vh.x - vl.x) / vcell) + 3; vy = int((vh.y - vl.y) / vcell) + 3; vz = int((vh.z - vl.z) / vcell) + 3;
        }
    }
    if (!doCaus && !doVol) return;

    std::vector<std::atomic<uint64_t>> cacc(doCaus ? (size_t)cw * ch * 3 : 0);
    std::vector<std::atomic<uint32_t>> ccnt(doCaus ? (size_t)cw * ch : 0);
    for (auto &a : ccnt) a.store(0, std::memory_order_relaxed);
    std::vector<std::atomic<uint64_t>> vacc(doVol ? (size_t)vx * vy * vz * 3 : 0);
    for (auto &a : cacc) a.store(0, std::memory_order_relaxed);
    for (auto &a : vacc) a.store(0, std::memory_order_relaxed);

    long perLight = N / (long)lights.size();
    float area = PI * R * R;
    float maxP = 0;
    for (auto *L : lights) maxP = std::max(maxP, maxc(L->col) * PI * (L->emitAt ? L->emitArea : area) / perLight);
    const double K = 4096.0 / maxP; // fixed-point scale (power units)
    const float e = S.epsBase * 4;

    auto addC = [&](V3 p, V3 pw) {
        V3 q = p - S.bdPoint;
        int x = int((dot(q, S.bdU) - cu0) / ccell), y = int((dot(q, S.bdV) - cv0) / ccell);
        if (x < 0 || y < 0 || x >= cw || y >= ch) return;
        ccnt[(size_t)y * cw + x].fetch_add(1, std::memory_order_relaxed);
        size_t k = ((size_t)y * cw + x) * 3;
        cacc[k].fetch_add((uint64_t)(pw.x * K + 0.5), std::memory_order_relaxed);
        cacc[k + 1].fetch_add((uint64_t)(pw.y * K + 0.5), std::memory_order_relaxed);
        cacc[k + 2].fetch_add((uint64_t)(pw.z * K + 0.5), std::memory_order_relaxed);
    };
    auto addV = [&](V3 p, V3 d, float len, V3 pw, V3 sigt) {
        float ds = vcell * 0.5f;
        int n = std::max(1, int(len / ds));
        ds = len / n;
        for (int i = 0; i < n; ++i) {
            float s = (i + 0.5f) * ds;
            V3 g = (p + d * s - vlo) / vcell;
            int x = (int)g.x, y = (int)g.y, z = (int)g.z;
            if (x < 0 || y < 0 || z < 0 || x >= vx || y >= vy || z >= vz) continue;
            V3 v = pw * vexp(-sigt * s) * ds;
            size_t k = (((size_t)z * vy + y) * vx + x) * 3;
            vacc[k].fetch_add((uint64_t)(v.x * K * 16 + 0.5), std::memory_order_relaxed);
            vacc[k + 1].fetch_add((uint64_t)(v.y * K * 16 + 0.5), std::memory_order_relaxed);
            vacc[k + 2].fetch_add((uint64_t)(v.z * K * 16 + 0.5), std::memory_order_relaxed);
        }
    };

    auto t0 = std::chrono::steady_clock::now();
    const long BLOCK = 16384;
    for (size_t li = 0; li < lights.size(); ++li) {
        const Light &L = *lights[li];
        V3 Ld = normalize(L.dir), t1, t2;
        onb(Ld, t1, t2);
        V3 P0 = L.col * (PI * (L.emitAt ? L.emitArea : area) / perLight);
        float cosMax = std::cos(L.angle);
        long blocks = (perLight + BLOCK - 1) / BLOCK;
        parallelFor((int)blocks, O.threads, [&](int bi) {
            for (long i = bi * BLOCK; i < std::min(perLight, (bi + 1) * BLOCK); ++i) {
                PathCtx pc;
                pc.rs = pcgHash((uint32_t)i * 2654435761u ^ pcgHash((uint32_t)li + 77u));
                pc.disp = false;
                double a1 = std::fmod(0.5 + i * 0.7548776662466927, 1.0), a2 = std::fmod(0.5 + i * 0.5698402909980532, 1.0);
                float r = R * std::sqrt((float)a1), ph = 2 * PI * (float)a2;
                V3 o = L.emitAt ? L.emitAt((float)a1, (float)a2) : C + Ld * (R * 3) + t1 * (r * std::cos(ph)) + t2 * (r * std::sin(ph));
                float cz = 1 - pc.next() * (1 - cosMax), sz = std::sqrt(std::max(0.f, 1 - cz * cz)), pp = 2 * PI * pc.next();
                V3 d = normalize(-Ld * cz + t1 * (sz * std::cos(pp)) + t2 * (sz * std::sin(pp)));
                pc.lam = (float)std::fmod(0.5 + i * 0.6180339887498949, 1.0);
                V3 pw = anyDispersion ? P0 * wavelengthWeight(pc.lam) : P0;
                bool spec = false;
                for (int bounce = 0; bounce < 12; ++bounce) {
                    float tb = backdropT(o, d);
                    float t;
                    int id;
                    if (!march(o, d, tb > 0 ? tb : S.tMax, t, id, 0)) {
                        if (tb > 0 && spec && doCaus) addC(o + d * tb, pw);
                        break;
                    }
                    const Material &m = S.mats[S.objs[id].mat];
                    if (m.type != MType::Dielectric) break;
                    V3 p = o + d * t;
                    V3 n = normal(id, p);
                    p = project(id, p, n);
                    if (dot(d, n) > 0) n = -n;
                    float ior = m.ior + m.dispersion * (pc.lam - 0.5f);
                    V3 mn = m.rough > 0 ? roughNormal(n, m.rough, pc) : n;
                    float ci = -dot(d, mn);
                    if (ci <= 0) { mn = n; ci = -dot(d, n); }
                    float F = fresnel(ci, 1.f, ior);
                    spec = true;
                    V3 td;
                    if (pc.next() < F * m.photonReflect || !refractDir(d, mn, 1.f / ior, td)) {
                        d = reflect(d, mn);
                        if (dot(d, n) <= 0) d = reflect(d, n);
                        o = p + n * e;
                        continue;
                    }
                    V3 ip = p - n * e, idir = td, sigt = m.absorb + m.scatter;
                    bool out = false;
                    for (int k = 0; k < 16; ++k) {
                        float len;
                        marchInside(id, ip, idir, len);
                        V3 q = ip + idir * len;
                        if (doVol && maxc(m.scatter) > 0) addV(ip, idir, len, pw, sigt);
                        pw = pw * vexp(-sigt * len);
                        if (maxc(pw) * K < 0.5) break;
                        V3 n2 = normal(id, q);
                        V3 mn2 = m.rough > 0 ? roughNormal(n2, m.rough, pc) : n2;
                        float c2 = dot(idir, mn2);
                        if (c2 <= 0) { mn2 = n2; c2 = dot(idir, n2); }
                        float F2 = fresnel(c2, ior, 1.f);
                        V3 od;
                        if (pc.next() < F2 || !refractDir(idir, -mn2, ior, od)) {
                            V3 rd = reflect(idir, mn2);
                            if (dot(rd, n2) >= 0) rd = reflect(idir, n2);
                            idir = rd;
                            ip = q - n2 * e;
                            continue;
                        }
                        o = q + n2 * e;
                        d = od;
                        out = true;
                        break;
                    }
                    if (!out) break;
                }
            }
        });
    }
    // resolve grids
    if (doCaus) {
        caus.assign((size_t)cw * ch, V3(0));
        double conv = 1.0 / (K * ccell * ccell);
        for (size_t i = 0; i < caus.size(); ++i)
            caus[i] = V3((float)(cacc[i * 3].load() * conv), (float)(cacc[i * 3 + 1].load() * conv), (float)(cacc[i * 3 + 2].load() * conv));
        // Adaptive density estimate: a sharp gaussian where many photons
        // landed, a wide one where few did (keeps sparse light smooth).
        auto blur2 = [&](std::vector<V3> &g, float sig) {
            int rad = std::max(1, int(sig * 3));
            std::vector<float> ker(rad * 2 + 1);
            float ks = 0;
            for (int i = -rad; i <= rad; ++i) ks += ker[i + rad] = std::exp(-0.5f * i * i / (sig * sig));
            for (auto &k : ker) k /= ks;
            std::vector<V3> tmp(g.size());
            parallelFor(ch, O.threads, [&](int y) {
                for (int x = 0; x < cw; ++x) {
                    V3 s(0);
                    for (int i = -rad; i <= rad; ++i) { int xx = x + i; if (xx >= 0 && xx < cw) s += g[(size_t)y * cw + xx] * ker[i + rad]; }
                    tmp[(size_t)y * cw + x] = s;
                }
            });
            parallelFor(ch, O.threads, [&](int y) {
                for (int x = 0; x < cw; ++x) {
                    V3 s(0);
                    for (int i = -rad; i <= rad; ++i) { int yy = y + i; if (yy >= 0 && yy < ch) s += tmp[(size_t)yy * cw + x] * ker[i + rad]; }
                    g[(size_t)y * cw + x] = s;
                }
            });
        };
        float sig = S.causticBlur * O.causticResScale;
        std::vector<V3> cnt(caus.size()), wide = caus;
        for (size_t i = 0; i < cnt.size(); ++i) cnt[i] = V3((float)ccnt[i].load());
        blur2(caus, sig);
        blur2(cnt, sig);
        blur2(wide, sig * 5.f);
        float area = 2 * PI * sig * sig;
        for (size_t i = 0; i < caus.size(); ++i) {
            float w = smoothstep(12.f, 160.f, cnt[i].x * area);
            caus[i] = mix(wide[i], caus[i], w);
        }
    }
    if (doVol) {
        size_t n = (size_t)vx * vy * vz;
        vol.assign(n, V3(0));
        double conv = 1.0 / (K * 16 * vcell * vcell * vcell * 4 * PI);
        for (size_t i = 0; i < n; ++i)
            vol[i] = V3((float)(vacc[i * 3].load() * conv), (float)(vacc[i * 3 + 1].load() * conv), (float)(vacc[i * 3 + 2].load() * conv));
        float sig = S.volBlur;
        if (sig > 0) {
            int rad = std::max(1, int(sig * 2.5f));
            std::vector<float> ker(rad * 2 + 1);
            float ks = 0;
            for (int i = -rad; i <= rad; ++i) ks += ker[i + rad] = std::exp(-0.5f * i * i / (sig * sig));
            for (auto &k : ker) k /= ks;
            std::vector<V3> tmp(n);
            int dims[3] = {vx, vy, vz};
            size_t strides[3] = {1, (size_t)vx, (size_t)vx * vy};
            for (int ax = 0; ax < 3; ++ax) {
                parallelFor(vz, O.threads, [&](int z) {
                    for (int y = 0; y < vy; ++y)
                        for (int x = 0; x < vx; ++x) {
                            int c[3] = {x, y, z};
                            size_t base = ((size_t)z * vy + y) * vx + x;
                            V3 s(0);
                            for (int i = -rad; i <= rad; ++i) {
                                int cc = c[ax] + i;
                                if (cc < 0 || cc >= dims[ax]) continue;
                                s += vol[base + (long)i * (long)strides[ax]] * ker[i + rad];
                            }
                            tmp[base] = s;
                        }
                });
                vol.swap(tmp);
            }
        }
    }
    double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    if (O.verbose) std::fprintf(stderr, "  photons: %ld in %.1fs (caustic grid %dx%d, volume %dx%dx%d)\n", N, secs, cw, ch, vx, vy, vz);
}

void Renderer::prepare() { photonPass(); }

// ------------------------------------------------------------------ sampling
V3 Renderer::samplePixel(int x, int y, int s) {
    if (O.region[2] > 0) { x += O.region[0]; y += O.region[1]; }
    uint32_t pix = (uint32_t)(y * 7919 + x) * 0x9E3779B1u;
    float h1 = hashF(pix ^ 0x1234u), h2 = hashF(pix ^ 0xBEEFu), h3 = hashF(pix ^ 0x7777u), h4 = hashF(pix ^ 0x3131u), h5 = hashF(pix ^ 0x5A5Au);
    float jx = fract(0.5f + s * 0.7548776662f + h1), jy = fract(0.5f + s * 0.5698402910f + h2);
    // Halton(2,3) for the lens
    auto halton = [](int i, int b) { float f = 1, r = 0; while (i > 0) { f /= b; r += f * (i % b); i /= b; } return r; };
    float lu = fract(halton(s + 1, 2) + h3), lv = fract(halton(s + 1, 3) + h4);
    PathCtx pc;
    pc.rs = pcgHash(pix + pcgHash((uint32_t)s * 0x632BE5ABu + 1u));
    pc.lam = fract(0.5f + s * 0.6180339887f + h5);
    pc.disp = false;
    float fx = x, fy = y;
    float sx = ((fx + jx) / W * 2 - 1) * aspect * tanHalf + S.shiftX * tanHalf;
    float sy = (1 - (fy + jy) / H * 2) * tanHalf + S.shiftY * tanHalf;
    V3 dir = normalize(cf + cr * sx + cu * sy);
    V3 o = S.camPos;
    if (S.aperture > 0) {
        V3 fp = S.camPos + dir * (focus / dot(dir, cf));
        float r = S.aperture * std::sqrt(lu), a = 2 * PI * lv;
        o = S.camPos + cr * (r * std::cos(a)) + cu * (r * std::sin(a));
        dir = normalize(fp - o);
    }
    V3 c = radiance(o, dir, 0, pc, pixCone * 0.5f);
    if (pc.disp) c = c * wavelengthWeight(pc.lam);
    if (!(c.x == c.x) || !(c.y == c.y) || !(c.z == c.z)) c = V3(0);
    return vmin(c, V3(64.f)); // firefly clamp
}

Image Renderer::render() {
    int RW = O.region[2] > 0 ? O.region[2] : W, RH = O.region[2] > 0 ? O.region[3] : H;
    struct Acc { V3 sum; double s1 = 0, s2 = 0; int n = 0; };
    std::vector<Acc> acc((size_t)RW * RH);
    int sppMin = O.sppMin > 0 ? O.sppMin : S.sppMin, sppMax = O.sppMax > 0 ? O.sppMax : S.sppMax;
    std::vector<int> target((size_t)RW * RH, sppMin);
    auto t0 = std::chrono::steady_clock::now();
    auto perc = [&](V3 c) { float l = luma(c) * S.exposure; return std::sqrt(l / (1 + l)); };
    // per-pixel noise is less visible on a dense (4K) frame
    const float thresh = S.adaptThresh * std::sqrt(std::max(1.f, W / 960.f));
    for (int pass = 0; pass < 8; ++pass) {
        std::atomic<long> added{0};
        parallelFor(RH, O.threads, [&](int y) {
            long cnt = 0;
            for (int x = 0; x < RW; ++x) {
                Acc &a = acc[(size_t)y * RW + x];
                int tgt = target[(size_t)y * RW + x];
                while (a.n < tgt) {
                    V3 c = samplePixel(x, y, a.n);
                    a.sum += c;
                    double v = perc(c);
                    a.s1 += v; a.s2 += v * v;
                    a.n++;
                    cnt++;
                }
            }
            added += cnt;
        });
        if (O.verbose) {
            double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            std::fprintf(stderr, "  pass %d: %ld samples, %.1fs\n", pass, added.load(), secs);
        }
        if (pass > 0 && added.load() == 0) break;
        // error estimate, dilated
        std::vector<float> err((size_t)RW * RH);
        for (size_t i = 0; i < acc.size(); ++i) {
            const Acc &a = acc[i];
            double m = a.s1 / a.n, var = std::max(0.0, a.s2 / a.n - m * m);
            err[i] = (float)std::sqrt(var / a.n);
        }
        long more = 0;
        for (int y = 0; y < RH; ++y)
            for (int x = 0; x < RW; ++x) {
                float e = 0;
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx) {
                        int xx = std::clamp(x + dx, 0, RW - 1), yy = std::clamp(y + dy, 0, RH - 1);
                        float w = (dx == 0 && dy == 0) ? 1.f : 0.6f;
                        e = std::max(e, err[(size_t)yy * RW + xx] * w);
                    }
                size_t i = (size_t)y * RW + x;
                if (e > thresh && acc[i].n < sppMax) { target[i] = std::min(sppMax, acc[i].n * 2); more++; }
            }
        if (more == 0) break;
    }
    Image img;
    img.w = RW; img.h = RH;
    img.px.resize(acc.size());
    double tot = 0;
    for (size_t i = 0; i < acc.size(); ++i) { img.px[i] = acc[i].sum / float(acc[i].n); tot += acc[i].n; }
    if (O.verbose) std::fprintf(stderr, "  average spp %.1f\n", tot / acc.size());
    return img;
}

// ------------------------------------------------------------------ post
static void boxBlur(std::vector<V3> &img, int w, int h, int r, int threads) {
    if (r < 1) return;
    std::vector<V3> tmp(img.size());
    parallelFor(h, threads, [&](int y) {
        const V3 *row = &img[(size_t)y * w];
        double sx = 0, sy = 0, sz = 0;
        for (int i = -r; i <= r; ++i) { V3 c = row[std::clamp(i, 0, w - 1)]; sx += c.x; sy += c.y; sz += c.z; }
        float inv = 1.f / (2 * r + 1);
        for (int x = 0; x < w; ++x) {
            tmp[(size_t)y * w + x] = V3((float)sx * inv, (float)sy * inv, (float)sz * inv);
            V3 a = row[std::clamp(x + r + 1, 0, w - 1)], b = row[std::clamp(x - r, 0, w - 1)];
            sx += a.x - b.x; sy += a.y - b.y; sz += a.z - b.z;
        }
    });
    parallelFor(w, threads, [&](int x) {
        double sx = 0, sy = 0, sz = 0;
        for (int i = -r; i <= r; ++i) { V3 c = tmp[(size_t)std::clamp(i, 0, h - 1) * w + x]; sx += c.x; sy += c.y; sz += c.z; }
        float inv = 1.f / (2 * r + 1);
        for (int y = 0; y < h; ++y) {
            img[(size_t)y * w + x] = V3((float)sx * inv, (float)sy * inv, (float)sz * inv);
            V3 a = tmp[(size_t)std::clamp(y + r + 1, 0, h - 1) * w + x], b = tmp[(size_t)std::clamp(y - r, 0, h - 1) * w + x];
            sx += a.x - b.x; sy += a.y - b.y; sz += a.z - b.z;
        }
    });
}
static void gaussBlur(std::vector<V3> &img, int w, int h, float sigma, int threads) {
    // three box passes approximate a gaussian
    float wIdeal = std::sqrt(12 * sigma * sigma / 3 + 1);
    int r = std::max(1, int((wIdeal - 1) / 2 + 0.5f));
    for (int i = 0; i < 3; ++i) boxBlur(img, w, h, r, threads);
}

static V3 tmAgX(V3 v) {
    V3 a(0.842479062253094f * v.x + 0.0784335999999992f * v.y + 0.0792237451477643f * v.z,
         0.0423282422610123f * v.x + 0.878468636469772f * v.y + 0.0791661274605434f * v.z,
         0.0423756549057051f * v.x + 0.0784336f * v.y + 0.879142973793104f * v.z);
    const float mn = -12.47393f, mx = 4.026069f;
    auto f = [&](float x) {
        x = clampf(std::log2(std::max(x, 1e-10f)), mn, mx);
        x = (x - mn) / (mx - mn);
        float x2 = x * x, x4 = x2 * x2;
        return 15.5f * x4 * x2 - 40.14f * x4 * x + 31.96f * x4 - 6.868f * x2 * x + 0.4298f * x2 + 0.1191f * x - 0.00232f;
    };
    V3 b(f(a.x), f(a.y), f(a.z));
    V3 o(1.19687900512017f * b.x - 0.0980208811401368f * b.y - 0.0990297440797205f * b.z,
         -0.0528968517574562f * b.x + 1.15190312990417f * b.y - 0.0989611768448433f * b.z,
         -0.0529716355144438f * b.x - 0.0980434501171241f * b.y + 1.15107367264116f * b.z);
    return vpow(vmax(o, V3(0)), 2.2f); // back to linear
}
static V3 tmACES(V3 v) {
    V3 a(0.59719f * v.x + 0.35458f * v.y + 0.04823f * v.z, 0.07600f * v.x + 0.90834f * v.y + 0.01566f * v.z,
         0.02840f * v.x + 0.13383f * v.y + 0.83777f * v.z);
    auto f = [](float x) { return (x * (x + 0.0245786f) - 0.000090537f) / (x * (0.983729f * x + 0.4329510f) + 0.238081f); };
    V3 b(f(a.x), f(a.y), f(a.z));
    V3 o(1.60475f * b.x - 0.53108f * b.y - 0.07367f * b.z, -0.10208f * b.x + 1.10813f * b.y - 0.00605f * b.z,
         -0.00327f * b.x - 0.07276f * b.y + 1.07602f * b.z);
    return vmin(vmax(o, V3(0)), V3(1));
}
static V3 tmNeutral(V3 c) {
    const float start = 0.8f - 0.04f, desat = 0.15f;
    float x = minc(c);
    float off = x < 0.08f ? x - 6.25f * x * x : 0.04f;
    c = c - V3(off);
    float peak = maxc(c);
    if (peak < start) return c;
    float d = 1 - start;
    float np = 1 - d * d / (peak + d - start);
    c = c * (np / peak);
    float g = 1 - 1 / (desat * (peak - np) + 1);
    return mix(c, V3(np), g);
}
static float linToSrgb(float c) {
    c = saturate(c);
    return c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1 / 2.4f) - 0.055f;
}

std::vector<uint8_t> Renderer::post(const Scene &S, const Image &hdr, int fullW, int fullH, int x0, int y0) {
    int w = hdr.w, h = hdr.h;
    int threads = std::max(1u, std::thread::hardware_concurrency());
    std::vector<V3> c(hdr.px.size());
    for (size_t i = 0; i < c.size(); ++i) c[i] = hdr.px[i] * S.exposure;
    if (S.bloom > 0) {
        std::vector<V3> br(c.size());
        for (size_t i = 0; i < c.size(); ++i) {
            float l = maxc(c[i]);
            float k = std::max(l - S.bloomThreshold, 0.f);
            k = k * k / (k + 0.5f);
            br[i] = l > 0 ? c[i] * (k / l) : V3(0);
        }
        float r0 = S.bloomRadius * fullW;
        std::vector<V3> b1 = br;
        gaussBlur(b1, w, h, r0, threads);
        std::vector<V3> b2 = b1;
        gaussBlur(b2, w, h, r0 * 4, threads);
        std::vector<V3> b3 = b2;
        gaussBlur(b3, w, h, r0 * 12, threads);
        for (size_t i = 0; i < c.size(); ++i) c[i] += (b1[i] * 0.45f + b2[i] * 0.35f + b3[i] * 0.2f) * S.bloom;
    }
    std::vector<uint8_t> out((size_t)w * h * 3);
    parallelFor(h, threads, [&](int y) {
        for (int x = 0; x < w; ++x) {
            float fx = (x0 + x + 0.5f) / fullW, fy = (y0 + y + 0.5f) / fullH;
            V3 v = c[(size_t)y * w + x];
            // vignette
            float dx = (fx - 0.5f) * 2, dy = (fy - 0.5f) * 2 * (fullH / float(fullW)) * 1.25f;
            float r2 = dx * dx + dy * dy;
            v = v * (1 - S.vignette * smoothstep(0.15f, 1.6f, r2));
            V3 m = S.tonemap == 1 ? tmACES(v) : (S.tonemap == 2 ? tmNeutral(v) : tmAgX(v));
            float l = luma(m);
            m = vmax(V3(l) + (m - V3(l)) * S.saturation, V3(0));
            V3 dsp(linToSrgb(m.x), linToSrgb(m.y), linToSrgb(m.z));
            if (S.contrast != 1.f) {
                auto curve = [&](float t) { float a = std::pow(t, S.contrast), b = std::pow(1 - t, S.contrast); return a / (a + b); };
                dsp = V3(curve(dsp.x), curve(dsp.y), curve(dsp.z));
            }
            if (S.grade) dsp = S.grade(dsp, fx, fy);
            // grain (luma) + TPDF dither
            uint32_t hi = (uint32_t)((y0 + y) * 65537 + (x0 + x)) * 0x9E3779B1u;
            float g1 = hashF(hi ^ 0xA11u), g2 = hashF(hi ^ 0xB22u), g3 = hashF(hi ^ 0xC33u), g4 = hashF(hi ^ 0xD44u);
            float gauss = (g1 + g2 + g3 + g4 - 2.f) * 1.732f;
            float ll = luma(dsp);
            float gr = gauss * S.grain * (0.35f + 2.6f * ll * (1 - ll)) * std::min(1.f, fullW / 3840.f);
            for (int k = 0; k < 3; ++k) {
                float ch = (k == 0 ? dsp.x : (k == 1 ? dsp.y : dsp.z)) + gr;
                float dith = (hashF(hi ^ (0x51u + k * 17u)) + hashF(hi ^ (0x93u + k * 31u)) - 1.f) / 255.f;
                int q = (int)std::floor(saturate(ch + dith) * 255.f + 0.5f);
                out[((size_t)y * w + x) * 3 + k] = (uint8_t)std::clamp(q, 0, 255);
            }
        }
    });
    return out;
}

bool writePFM(const std::string &path, const Image &img) {
    FILE *f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    std::fprintf(f, "PF\n%d %d\n-1.0\n", img.w, img.h);
    for (int y = img.h - 1; y >= 0; --y) std::fwrite(&img.px[(size_t)y * img.w], sizeof(V3), img.w, f);
    std::fclose(f);
    return true;
}
bool readPFM(const std::string &path, Image &img) {
    FILE *f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    char hdr[3] = {0};
    float scale;
    if (std::fscanf(f, "%2s %d %d %f", hdr, &img.w, &img.h, &scale) != 4) { std::fclose(f); return false; }
    std::fgetc(f);
    img.px.resize((size_t)img.w * img.h);
    for (int y = img.h - 1; y >= 0; --y)
        if (std::fread(&img.px[(size_t)y * img.w], sizeof(V3), img.w, f) != (size_t)img.w) { std::fclose(f); return false; }
    std::fclose(f);
    return true;
}

} // namespace wr
