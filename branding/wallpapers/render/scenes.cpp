// The Zirah wallpapers. Units are arbitrary; with the default camera
// (z = 16, 30 degree fov) the frame spans about x -6.9..6.9 and y -4.3..4.3
// at z = 0. Busy detail stays out of the top strip (bar), the bottom centre
// (dock) and the right edge (desktop icons).
#include "scene.h"

namespace wr {

namespace {

struct Glow { V3 dir; float size; V3 col; };
struct EnvDef {
    V3 up{0, 1, 0};
    V3 top, horizon, bottom;
    float topExp = 0.6f, bottomExp = 0.6f;
    std::vector<SoftBox> boxes;
    std::vector<Glow> glows;
};
std::function<V3(V3, float)> makeEnv(const EnvDef &e) {
    return [e](V3 d, float blur) {
        float y = dot(d, e.up);
        V3 c = y > 0 ? mix(e.horizon, e.top, std::pow(y, e.topExp)) : mix(e.horizon, e.bottom, std::pow(-y, e.bottomExp));
        for (const SoftBox &b : e.boxes) c += b.eval(d, blur);
        for (const Glow &g : e.glows) {
            float k = 1 - dot(d, g.dir);
            c += g.col * std::exp(-k / (g.size + blur * 0.5f));
        }
        return c;
    };
}

Material glassMat(V3 absorb, float ior = 1.5f, float disp = 0.02f) {
    Material m;
    m.type = MType::Dielectric;
    m.ior = ior;
    m.dispersion = disp;
    m.absorb = absorb;
    return m;
}
Material frostMat(V3 absorb, float rough, V3 scatter, V3 glow, float ior = 1.45f) {
    Material m = glassMat(absorb, ior, 0.f);
    m.rough = rough;
    m.scatter = scatter;
    m.glowAmbient = glow;
    return m;
}
// Beer-Lambert absorption that tints white light to `col` over `dist`.
V3 absorbFor(V3 col, float dist) {
    return V3(-std::log(std::max(col.x, 1e-3f)), -std::log(std::max(col.y, 1e-3f)), -std::log(std::max(col.z, 1e-3f))) / dist;
}

std::shared_ptr<Sweep> sweep(const std::vector<V3> &ctrl, V3 up, Sweep::Profile pf, int samples = 600, bool fixedUp = false) {
    auto sw = std::make_shared<Sweep>();
    sw->fixedUp = fixedUp;
    sw->build(ctrl, up, pf, samples);
    sw->buildGrid();
    return sw;
}
void addSweep(Scene &s, int mat, std::shared_ptr<Sweep> sw, float lip = 0.85f) {
    s.add(mat, sw->bc, sw->br, [sw, lip](V3 p) { return sw->eval(p) * lip; });
}

std::vector<V3> helix(V3 A, V3 B, float turns, std::function<float(float)> radius, float phase, int n) {
    V3 ax = normalize(B - A), e1, e2;
    onb(ax, e1, e2);
    std::vector<V3> pts;
    for (int i = -1; i <= n + 1; ++i) {
        float s = i / (float)n, th = phase + 2 * PI * turns * s;
        pts.push_back(mix(A, B, s) + (e1 * std::cos(th) + e2 * std::sin(th)) * radius(saturate(s)));
    }
    return pts;
}

void wallBackdrop(Scene &s, float z) {
    s.backdrop = true;
    s.bdPoint = {0, 0, z};
    s.bdNormal = {0, 0, 1}; s.bdU = {1, 0, 0}; s.bdV = {0, 1, 0};
}

void glassEnv(Scene &s, V3 key) {
    EnvDef e;
    e.top = hex(0x0B1E3F) * 0.15f; e.horizon = hex(0x0E3358) * 0.15f; e.bottom = hex(0x040A16) * 0.06f;
    e.boxes.push_back(SoftBox(key, V3(0, 1, 0), 0.28f, 0.4f, V3(14.f), 0.03f, 0.4f));
    e.boxes.push_back(SoftBox(V3(-0.85f, 0.15f, 0.5f), V3(0, 1, 0), 0.55f, 1.1f, hex(0x22D3EE) * 5.f, 0.25f, 0.6f, 0.5f));
    e.boxes.push_back(SoftBox(V3(0.85f, 0.05f, 0.5f), V3(0, 1, 0), 0.55f, 1.1f, hex(0x7C3AED) * 3.2f, 0.25f, 0.6f, 0.5f));
    e.boxes.push_back(SoftBox(V3(0.05f, 0.95f, 0.25f), V3(0, 0, -1), 1.3f, 0.04f, V3(5.f), 0.015f, 1.f));
    e.boxes.push_back(SoftBox(V3(0.92f, -0.1f, 0.35f), V3(0, 1, 0), 0.03f, 1.3f, V3(8.f), 0.01f, 1.f));
    e.glows.push_back({normalize(V3(0.0f, -0.4f, 1.f)), 0.15f, hex(0x1D4ED8) * 0.6f});
    s.env = makeEnv(e);
    EnvDef a = e;
    a.boxes.clear();
    s.ambientEnv = [f = makeEnv(a)](V3 d) { return f(d, 0.f); };
}

// Dark wall that shows caustics: light albedo, weak direct light, an emissive glow pool.
void glassWall(Scene &s, float z, V3 poolC, float poolR, V3 poolCol) {
    wallBackdrop(s, z);
    s.bdAlbedo = [](V3 p) { return hex(0xA9C1E0); };
    s.bdEmit = [poolC, poolR, poolCol](V3 p) {
        float r2 = sq(p.x - poolC.x) + sq(p.y - poolC.y) * 1.3f;
        float pool = std::exp(-r2 / (poolR * poolR));
        float wide = std::exp(-r2 / (poolR * poolR * 6.f));
        return hex(0x030A18) * 0.6f + hex(0x0B3A70) * (1.2f * wide) + poolCol * pool;
    };
}

// ================================================================== GLASS
// Deep navy, clear refractive glass, bright caustics.

void glassCommon(Scene &s, V3 key) {
    s.lights.push_back({key, hex(0xBFEFFF) * 3.f, 0.015f, true, 0.06f});
    s.lights.push_back({normalize(V3(0.75f, -0.3f, 0.6f)), hex(0x8B5CF6) * 2.f, 0.02f, true, 0.04f});
    glassEnv(s, key);
    s.ambient = 0.5f;
    s.aoDist = 0.8f;
    s.causticBlur = 1.2f;
    s.tonemap = 1;
    s.exposure = 0.3f;
    s.bloom = 0.08f;
    s.vignette = 0.5f;
    s.saturation = 1.1f;
    s.sppMin = 8; s.sppMax = 64;
}

// A soft, wavy band of light on the wall behind the glass (teal -> blue -> violet),
// so the glass has something bright to bend.
std::function<V3(V3)> auroraEmit(V3 c, float tilt, float width, float gain) {
    return [=](V3 p) {
        float x = p.x - c.x, y = p.y - c.y;
        float line = tilt * x + 0.55f * std::sin(0.55f * x + 0.8f) + 0.25f * std::sin(1.3f * x - 0.4f);
        float d = (y - line) / width;
        float core = std::exp(-d * d), halo = std::exp(-d * d * 0.18f);
        float along = smoothstep(-9.f, 7.f, x);
        V3 col = along < 0.5f ? mix(hex(0x14B8C8), hex(0x1D6FF2), along * 2) : mix(hex(0x1D6FF2), hex(0x7C4DFF), along * 2 - 1);
        float fade = std::exp(-sq(x + 1.5f) / 60.f);
        float r2 = sq(p.x + 1.5f) + sq(p.y) * 1.6f;
        V3 base = hex(0x020814) * 0.6f + hex(0x0B2F5E) * (1.1f * std::exp(-r2 / 40.f));
        return base + col * (gain * fade * (0.9f * core + 0.25f * halo));
    };
}

void glassOrbs(Scene &s) {
    s.camPos = {0, 0, 16};
    s.fov = 30;
    wallBackdrop(s, -4.5f);
    s.bdAlbedo = [](V3 p) { return hex(0xA9C1E0); };
    s.bdEmit = auroraEmit(V3(-2.0f, 0.0f, 0), 0.38f, 0.9f, 2.2f);
    int glass = s.addMat(glassMat(absorbFor(hex(0xE6F6FF), 3.f), 1.52f, 0.035f));
    struct Sp { V3 c; float r; };
    for (Sp sp : {Sp{{-4.1f, -1.0f, 0.4f}, 2.25f}, Sp{{-0.5f, 1.7f, -1.4f}, 1.3f}, Sp{{1.5f, -1.4f, 1.4f}, 0.55f},
                  Sp{{-5.7f, 2.7f, -2.2f}, 0.62f}, Sp{{2.4f, 2.6f, -3.0f}, 0.36f}, Sp{{-2.9f, 1.15f, 7.5f}, 0.4f},
                  Sp{{0.8f, 0.1f, -0.2f}, 0.24f}})
        s.add(glass, sp.c, sp.r, [sp](V3 p) { return sdSphere(p - sp.c, sp.r); });
    glassCommon(s, normalize(V3(-0.55f, 0.6f, 0.62f)));
    s.photons = 150000000;
    s.aperture = 0.1f;
    s.focusDist = 16.3f;
    s.sppMax = 128;
}

void glassRibbon(Scene &s) {
    s.camPos = {0, 0, 16};
    s.fov = 30;
    wallBackdrop(s, -4.2f);
    s.bdAlbedo = [](V3 p) { return hex(0xA9C1E0); };
    s.bdEmit = auroraEmit(V3(-2.2f, -0.3f, 0), 0.55f, 1.0f, 2.0f);
    int glass = s.addMat(glassMat(absorbFor(hex(0xDDF4FF), 3.f), 1.5f, 0.04f));
    Sweep::Profile pf;
    pf.width = [](float t) { return 0.78f * (0.7f + 0.3f * smoothstep(1.f, 0.55f, t)); };
    pf.thick = [](float t) { return 0.16f; };
    pf.round = [](float t) { return 0.16f; };
    pf.twist = [](float t) { return 0.f; };
    V3 A(-12.0f, -8.2f, 1.6f), B(-0.3f, 1.5f, -1.4f);
    auto ctrl = helix(A, B, 3.6f, [](float s) { return 2.3f - 0.9f * s; }, 0.9f, 48);
    auto sw = sweep(ctrl, normalize(B - A), pf, 900, true);
    addSweep(s, glass, sw, 0.85f);
    glassCommon(s, normalize(V3(-0.6f, 0.55f, 0.58f)));
    s.photons = 150000000;
    s.splitDepth = 1;
    s.sppMax = 48;
}

void glassLiquid(Scene &s) {
    s.camPos = {0, 0, 16};
    s.fov = 30;
    wallBackdrop(s, -4.0f);
    s.bdAlbedo = [](V3 p) { return hex(0xA9C1E0); };
    s.bdEmit = auroraEmit(V3(-2.4f, 0.2f, 0), 0.3f, 0.85f, 2.2f);
    int glass = s.addMat(glassMat(absorbFor(hex(0xD5F1FF), 3.f), 1.47f, 0.03f));
    // two bodies of liquid glass pulling apart, joined by a smooth neck
    V3 c1(-4.2f, -1.1f, 0.3f), c2(-1.1f, 1.0f, -0.6f);
    M3 r1 = eulerInv(0, 0, 28);
    s.add(glass, {-2.8f, -0.1f, 0.0f}, 4.6f, [=](V3 p) {
        float d = sdEllipsoid(r1 * (p - c1), {2.3f, 1.75f, 1.7f});
        d = smin(d, sdSphere(p - c2, 1.2f), 1.6f);
        return d * 0.92f;
    });
    struct Sp { V3 c; float r; };
    for (Sp sp : {Sp{{0.9f, 2.25f, -1.1f}, 0.42f}, Sp{{1.9f, 2.75f, -1.3f}, 0.2f}, Sp{{-6.2f, -3.3f, 1.4f}, 0.34f},
                  Sp{{-0.3f, -2.2f, 1.8f}, 0.24f}})
        s.add(glass, sp.c, sp.r, [sp](V3 p) { return sdSphere(p - sp.c, sp.r); });
    glassCommon(s, normalize(V3(-0.35f, 0.75f, 0.55f)));
    s.photons = 150000000;
}

// ================================================================== FROSTED
// Light, airy: frosted translucent glass in pastel morning light.

void frostedEnv(Scene &s, V3 sunDir) {
    EnvDef e;
    e.top = hex(0xDCE8FA) * 0.9f; e.horizon = hex(0xF7F1EC) * 1.0f; e.bottom = hex(0xE9E4F2) * 0.7f;
    e.boxes.push_back(SoftBox(sunDir, V3(0, 1, 0), 0.4f, 0.4f, V3(6.f, 5.6f, 5.0f), 0.1f, 0.8f));
    e.boxes.push_back(SoftBox(V3(-0.8f, 0.3f, 0.5f), V3(0, 1, 0), 0.5f, 0.8f, hex(0xC7D2FE) * 2.0f, 0.15f, 0.6f));
    e.boxes.push_back(SoftBox(V3(0.2f, -0.6f, 0.8f), V3(0, 1, 0), 1.0f, 0.4f, hex(0xFFE4D6) * 1.2f, 0.2f, 0.6f));
    s.env = makeEnv(e);
    EnvDef a = e;
    a.boxes.clear();
    s.ambientEnv = [f = makeEnv(a)](V3 d) { return f(d, 0.f); };
}

// pale pastel wall: peach at the lower left, lavender, then pale blue at the upper right
std::function<V3(V3)> frostedWall() {
    return [](V3 p) {
        float t = smoothstep(-8.f, 8.f, p.x * 0.8f + p.y * 0.6f);
        V3 a = hex(0xFBE6DE), b = hex(0xEEE8F8), c = hex(0xE3EEFB);
        return (t < 0.5f ? mix(a, b, t * 2) : mix(b, c, t * 2 - 1)) * 0.92f;
    };
}

// Frosted glass: a slightly rough skin around a milky, glowing body.
Material frostedGlass(V3 tint, float scatter, float glow, float rough = 0.05f) {
    Material m;
    m.type = MType::Dielectric;
    m.ior = 1.45f;
    m.rough = rough;
    m.absorb = absorbFor(mix(tint, V3(1), 0.35f), 1.0f) * 0.6f;
    m.scatter = V3(scatter);
    m.glowAmbient = tint * glow;
    return m;
}

void frostedCommon(Scene &s, V3 sun) {
    s.lights.push_back({sun, V3(2.6f, 2.45f, 2.25f), 0.06f, true});
    s.lights.push_back({normalize(V3(-0.7f, 0.2f, 0.7f)), hex(0xC7D2FE) * 0.5f, 0.15f, false});
    frostedEnv(s, sun);
    s.ambient = 0.45f;
    s.aoDist = 0.7f;
    s.aoStrength = 0.5f;
    s.causticBlur = 7.f; // frosted glass spreads light: no sharp fold caustics
    s.volRes = 150;
    s.volBlur = 1.5f;
    s.volScale = 0.6f;
    s.tonemap = 2;
    s.exposure = 0.9f;
    s.bloom = 0.05f;
    s.bloomThreshold = 1.2f;
    s.vignette = 0.06f;
    s.saturation = 1.12f;
    s.contrast = 1.06f;
    s.sppMin = 8; s.sppMax = 64;
}

void frostedVeil(Scene &s) {
    s.camPos = {0, 0, 16};
    s.fov = 30;
    wallBackdrop(s, -2.4f);
    s.bdAlbedo = frostedWall();
    struct Petal { float ang, len, wid, bend, lift; uint32_t col; };
    // a loose bloom opening towards the upper right
    std::vector<Petal> petals = {
        {4, 7.4f, 1.5f, -0.6f, 1.6f, 0xFFC2AE}, {21, 8.4f, 1.65f, -0.5f, 2.2f, 0xAFC8FF}, {38, 8.8f, 1.75f, 0.4f, 1.5f, 0xCDB6FF},
        {55, 8.6f, 1.7f, 0.7f, 2.4f, 0xFFC6DF}, {72, 7.8f, 1.55f, 0.8f, 1.4f, 0xADDCFF}, {90, 6.6f, 1.35f, 0.9f, 2.0f, 0xD9C4FF},
        {110, 5.4f, 1.15f, 0.6f, 1.2f, 0xFFD2B4}};
    V3 O(-7.7f, -5.4f, -1.6f);
    int k = 0;
    for (const Petal &pt : petals) {
        float a = pt.ang * PI / 180.f;
        V3 dir(std::cos(a), std::sin(a), 0), side(-std::sin(a), std::cos(a), 0), up(0, 0, 1);
        V3 o = O + dir * 0.35f + up * (0.18f * k);
        float L = pt.len;
        std::vector<V3> ctrl = {o - dir * 0.6f, o, o + dir * (L * 0.33f) + side * (pt.bend * 0.25f) + up * (pt.lift * 0.25f),
                                o + dir * (L * 0.68f) + side * (pt.bend * 0.7f) + up * (pt.lift * 0.65f),
                                o + dir * L + side * pt.bend + up * pt.lift,
                                o + dir * (L + 0.8f) + side * (pt.bend * 1.1f) + up * (pt.lift * 1.6f)};
        Sweep::Profile pf;
        float W = pt.wid;
        // leaf outline; the width must change slowly along the curve (a sweep
        // whose width drops steeply, like sin(pi t) at the ends, tears there)
        pf.width = [W](float t) {
            return std::max(W * (0.75f + 0.25f * t) * smoothstep(0.f, 0.3f, t) * smoothstep(1.f, 0.42f, t), 0.02f);
        };
        pf.thick = [](float t) { return 0.05f; };
        pf.round = [](float t) { return 0.05f; };
        float tw = 0.35f * ((k % 2) ? 1.f : -1.f);
        pf.twist = [tw](float t) { return tw * t; };
        auto sw = sweep(ctrl, side, pf, 360);
        V3 col = hex(pt.col);
        int m = s.addMat(frostedGlass(col, 9.f, 1.6f));
        addSweep(s, m, sw, 0.8f);
        ++k;
    }
    frostedCommon(s, normalize(V3(0.55f, 0.65f, 0.55f)));
    s.photons = 60000000;
    s.sppMin = 4; s.sppMax = 24; // seven wide sweeps: the slowest scene
}

void frostedPebbles(Scene &s) {
    s.camPos = {0, 0, 16};
    s.fov = 30;
    wallBackdrop(s, -2.8f);
    s.bdAlbedo = frostedWall();
    struct Pb { V3 c; V3 r; V3 rot; uint32_t col; };
    std::vector<Pb> pbs = {
        {{-5.0f, -2.2f, 0.3f}, {2.5f, 0.85f, 1.8f}, {70, 14, -18}, 0xC9D8FF},
        {{-2.3f, 0.5f, -0.5f}, {1.7f, 0.62f, 1.25f}, {64, -22, 30}, 0xE0D2FF},
        {{-5.4f, 2.0f, -1.2f}, {1.15f, 0.48f, 0.9f}, {58, 30, 12}, 0xFFD9C6},
        {{-0.1f, -1.9f, 0.8f}, {0.95f, 0.4f, 0.74f}, {78, 10, -48}, 0xCDE9FF},
        {{-1.2f, 2.95f, -1.4f}, {0.62f, 0.28f, 0.5f}, {60, -35, 20}, 0xF6D2E6},
        {{1.4f, 1.0f, -0.9f}, {0.45f, 0.21f, 0.37f}, {70, 25, 60}, 0xFFE4C6},
        {{2.6f, 2.6f, -1.6f}, {0.28f, 0.14f, 0.24f}, {50, 5, 10}, 0xD8D0FF}};
    for (const Pb &b : pbs) {
        V3 col = hex(b.col);
        int m = s.addMat(frostedGlass(col, 4.f, 1.5f, 0.06f));
        M3 r = eulerInv(b.rot.x, b.rot.y, b.rot.z);
        V3 c = b.c, rr = b.r;
        s.add(m, c, maxc(rr) * 1.05f, [c, r, rr](V3 p) {
            V3 q = r * (p - c);
            // a smooth river pebble: a superellipsoid-ish rounded lozenge
            V3 a = vabs(q) / rr;
            float k = std::pow(std::pow(a.x, 2.6f) + std::pow(a.z, 2.6f), 1.f / 2.6f);
            float d = (std::pow(std::pow(k, 2.2f) + std::pow(a.y, 2.2f), 1.f / 2.2f) - 1.f) * minc(rr);
            return d * 0.8f;
        });
    }
    frostedCommon(s, normalize(V3(0.45f, 0.72f, 0.52f)));
    s.photons = 100000000;
}

void frostedCascade(Scene &s) {
    s.camPos = {0, 0, 16};
    s.fov = 30;
    wallBackdrop(s, -3.4f);
    s.bdAlbedo = frostedWall();
    // frosted glass panes, like the theme's own panels, fanning up from the lower left
    const uint32_t tints[] = {0xA9C4FF, 0xCDB8FF, 0xFFC4B0, 0xB4DAFF, 0xF2B8D8, 0xC2BCFF, 0xFFD2B6};
    for (int k = 0; k < 7; ++k) {
        float t = k / 6.f;
        V3 c(mixf(-5.0f, 0.0f, t) - 1.1f * std::sin(t * PI), mixf(-2.3f, 2.5f, t), mixf(1.2f, -1.8f, t));
        float w = mixf(2.5f, 1.05f, t), h = mixf(1.65f, 0.72f, t);
        M3 r = eulerInv(22.f + 12.f * std::sin(k * 1.3f), -42.f + 11.f * k, -20.f + 7.f * k);
        V3 col = hex(tints[k]);
        int m = s.addMat(frostedGlass(col, 10.f, 1.8f));
        s.add(m, c, std::sqrt(w * w + h * h) + 0.1f, [c, r, w, h](V3 p) {
            V3 q = r * (p - c);
            return extrudeRound(sdRoundRect2(q.x, q.y, w, h, 0.42f), q.z, 0.06f);
        });
    }
    frostedCommon(s, normalize(V3(0.5f, 0.62f, 0.6f)));
    s.photons = 100000000;
    s.aperture = 0.08f;
    s.focusDist = 16.0f;
    s.sppMax = 96;
}

// ================================================================== GEL
// Glossy, bubbly jelly in aqua / cobalt / sky.

// Jelly: coloured by absorption, slightly milky, glowing from inside.
Material gelMat(V3 tint, float dist, float glow, float scatter = 0.7f) {
    Material m = glassMat(absorbFor(tint, dist), 1.42f, 0.f); // no dispersion: invisible in jelly, but noisy
    m.scatter = V3(scatter);
    m.glowAmbient = mix(tint, V3(1), 0.3f) * glow;
    return m;
}
void gelEnv(Scene &s, V3 key) {
    EnvDef e;
    e.top = hex(0xBFE3FF) * 1.1f; e.horizon = hex(0xEAF6FF) * 1.3f; e.bottom = hex(0x5FB4FF) * 0.9f;
    e.boxes.push_back(SoftBox(key, V3(0, 0, -1), 0.95f, 0.42f, V3(14.f), 0.03f, 0.8f, 0.15f));
    e.boxes.push_back(SoftBox(V3(0.9f, 0.15f, 0.4f), V3(0, 1, 0), 0.08f, 0.7f, V3(5.f), 0.02f, 1.f));
    e.boxes.push_back(SoftBox(V3(-0.9f, -0.1f, 0.45f), V3(0, 1, 0), 0.12f, 0.6f, hex(0x7FD8FF) * 3.f, 0.03f, 1.f));
    e.boxes.push_back(SoftBox(V3(0.0f, -0.85f, 0.5f), V3(0, 0, 1), 1.2f, 0.5f, hex(0x9BE7FF) * 2.5f, 0.3f, 0.6f));
    s.env = makeEnv(e);
    EnvDef a = e;
    a.boxes.clear();
    s.ambientEnv = [f = makeEnv(a)](V3 d) { return f(d, 0.f); };
}
void gelCommon(Scene &s, V3 key) {
    s.lights.push_back({key, V3(2.7f, 2.75f, 2.8f), 0.07f, true});
    gelEnv(s, key);
    s.ambient = 0.6f;
    s.aoDist = 1.0f;
    s.aoStrength = 0.45f;
    s.causticBlur = 1.8f;
    s.volRes = 170;
    s.volBlur = 1.2f;
    s.volScale = 1.0f;
    s.tonemap = 0;
    s.exposure = 0.75f;
    s.bloom = 0.07f;
    s.bloomThreshold = 1.0f;
    s.vignette = 0.18f;
    s.saturation = 1.12f;
    s.sppMin = 8; s.sppMax = 96;
}

void gelDroplets(Scene &s) {
    s.camPos = {0, 0, 16};
    s.fov = 30;
    wallBackdrop(s, -5.5f);
    s.bdAlbedo = [](V3 p) {
        float t = smoothstep(-9.f, 9.f, p.y * 0.8f - p.x * 0.5f);
        return mix(hex(0x4F9CF5), hex(0xD2EAFF), t);
    };
    int aqua = s.addMat(gelMat(hex(0x18C8F0), 1.1f, 0.5f));
    int cobalt = s.addMat(gelMat(hex(0x2A7FF0), 1.8f, 0.45f));
    int sky = s.addMat(gelMat(hex(0x6CC0FF), 1.4f, 0.5f));
    struct Dp { V3 c; float r; int m; };
    std::vector<Dp> dps = {
        {{-3.5f, -0.7f, 0.4f}, 1.9f, cobalt}, {{-0.5f, 1.55f, -0.8f}, 1.05f, aqua}, {{-6.0f, 2.3f, -1.6f}, 0.85f, sky},
        {{1.0f, -1.7f, 1.4f}, 0.52f, aqua}, {{1.6f, 2.7f, -2.4f}, 0.42f, cobalt}, {{-6.2f, -3.2f, 4.5f}, 1.0f, sky},
        {{-2.0f, 2.55f, 3.0f}, 0.38f, aqua}, {{3.1f, -0.3f, -3.0f}, 0.36f, sky}, {{-2.6f, -3.4f, -2.2f}, 0.45f, aqua}};
    for (const Dp &d : dps) s.add(d.m, d.c, d.r, [d](V3 p) { return sdSphere(p - d.c, d.r); });
    // two falling teardrops
    struct Td { V3 a; float r; V3 dir; float len; int m; };
    for (Td t : {Td{{-1.2f, -0.9f, 1.8f}, 0.42f, normalize(V3(0.25f, 1.f, 0.1f)), 0.75f, aqua},
                 Td{{0.4f, 0.6f, 0.6f}, 0.26f, normalize(V3(0.3f, 1.f, 0.f)), 0.48f, sky}}) {
        V3 b = t.a + t.dir * t.len;
        s.add(t.m, t.a + t.dir * (t.len * 0.4f), t.r + t.len, [t, b](V3 p) { return sdRoundCone(p, t.a, b, t.r, 0.03f); });
    }
    gelCommon(s, normalize(V3(-0.2f, 0.9f, 0.4f)));
    s.photons = 120000000;
    s.aperture = 0.2f;
    s.focusDist = 15.6f;
    s.sppMax = 160;
}

void gelSwirl(Scene &s) {
    s.camPos = {0, 0, 16};
    s.fov = 30;
    wallBackdrop(s, -3.4f);
    s.bdAlbedo = [](V3 p) {
        float t = smoothstep(-8.f, 8.f, p.y * 0.7f - p.x * 0.5f);
        return mix(hex(0x2F7BEA), hex(0xD8F0FF), t);
    };
    // a jelly spiral in a plane tilted towards the viewer
    V3 C(-3.4f, 0.2f, 0.f);
    M3 tilt = rotAxis(V3(1, 0.3f, 0), -28.f);
    std::vector<V3> ctrl;
    for (int i = -1; i <= 41; ++i) {
        float t = i / 40.f, ang = 0.4f + t * 2 * PI * 1.55f, r = 4.6f * std::pow(0.36f, t);
        ctrl.push_back(C + tilt * V3(std::cos(ang) * r, std::sin(ang) * r, 0.25f * t));
    }
    Sweep::Profile pf;
    pf.width = [](float t) { return 0.95f * std::pow(0.5f, t); };
    pf.thick = pf.width;
    pf.round = pf.width;
    auto sw = sweep(ctrl, V3(0, 0, 1), pf, 700);
    std::vector<std::pair<V3, float>> bub;
    for (int i = 0; i < 30; ++i) {
        float t = 0.04f + 0.86f * fract(i * 0.618034f + 0.11f);
        int idx = int(t * (sw->P.size() - 1));
        float w = sw->W[idx];
        V3 off = sw->U[idx] * (0.5f * w * std::sin(i * 2.3f)) + sw->Vv[idx] * (0.45f * w * std::cos(i * 1.7f));
        bub.push_back({sw->P[idx] + off, w * (0.06f + 0.12f * fract(i * 0.37f + 0.2f))});
    }
    int gel = s.addMat(gelMat(hex(0x1570F5), 0.5f, 0.35f, 0.55f));
    V3 tipP = sw->P.back(), tailP = sw->P.front();
    float tipR = sw->W.back(), tailR = sw->W.front();
    s.add(gel, sw->bc, sw->br, [sw, bub, tipP, tipR, tailP, tailR](V3 p) {
        // round caps on both ends
        float d = std::min(sw->eval(p) * 0.85f, std::min(length(p - tipP) - tipR, length(p - tailP) - tailR));
        for (auto &b : bub) d = std::max(d, -(length(p - b.first) - b.second));
        return d;
    });
    gelCommon(s, normalize(V3(-0.25f, 0.9f, 0.4f)));
    s.photons = 120000000;
    s.splitDepth = 1;
    s.maxInternal = 4;
    s.sppMax = 48;
}

void gelRipple(Scene &s) {
    s.camPos = {0, 6.2f, 14};
    s.camTarget = {-0.8f, -0.6f, 0};
    s.fov = 30;
    s.backdrop = true;
    s.bdPoint = {0, -1.25f, 0};
    s.bdNormal = {0, 1, 0}; s.bdU = {1, 0, 0}; s.bdV = {0, 0, 1};
    s.bdAlbedo = [](V3 p) { return hex(0xF4FAFF); };
    V3 c0(-2.6f, 0, -1.2f);
    int gel = s.addMat(gelMat(hex(0x22A6F2), 2.2f, 0.25f, 0.25f));
    s.add(gel, {0, -0.6f, -30}, 60.f, [c0](V3 p) {
        V3 q = p - c0;
        float r = std::sqrt(q.x * q.x + q.z * q.z);
        float amp = 0.11f * std::exp(-r / 5.f) * smoothstep(0.f, 0.9f, r);
        float k = 3.0f;
        float h = amp * std::sin(k * r - 1.2f);
        float dh = amp * k * std::cos(k * r - 1.2f);
        float top = (p.y - h) / std::sqrt(1 + dh * dh);
        float box = sdRoundBox(p - V3(0, -0.6f, -30), V3(40, 0.62f, 40), 0.1f);
        return std::max(top, std::max(box, -1.22f - p.y));
    }, 0.2f);
    int drop = s.addMat(gelMat(hex(0x1D6BEA), 1.0f, 0.5f));
    V3 dc(-2.6f, 1.75f, -1.2f);
    s.add(drop, dc, 0.75f, [dc](V3 p) { return sdSphere(p - dc, 0.66f); });
    V3 d2(-0.2f, 1.0f, 1.6f);
    s.add(drop, d2, 0.3f, [d2](V3 p) { return sdSphere(p - d2, 0.24f); });
    gelCommon(s, normalize(V3(-0.3f, 0.85f, -0.45f)));
    s.fog = [](V3 c, V3 p) {
        float f = 1 - std::exp(-std::max(-p.z - 4.f, 0.f) / 40.f);
        return mix(c, hex(0xD6ECFF) * 1.3f, f);
    };
    s.volRes = 0;
    s.photons = 120000000;
    s.causticRegion[0] = -14; s.causticRegion[1] = 12; s.causticRegion[2] = -30; s.causticRegion[3] = 8;
    s.causticBlur = 1.5f;
}

// ================================================================== CLASSIC SOURCES
// Rendered at 1920x1200 and passed through `styler` (posterise / dither).
// Matte materials and simple strong lighting read best after quantising.

Material matte(V3 alb) { Material m; m.albedo = alb; return m; }

void classicSky(Scene &s, V3 top, V3 hor, V3 bot) {
    EnvDef e;
    e.top = top; e.horizon = hor; e.bottom = bot;
    s.env = makeEnv(e);
}

void unixDunes(Scene &s) {
    s.camPos = {0, 3.4f, 16};
    s.camTarget = {0, 0.2f, -4};
    s.fov = 32;
    auto h = [](float x, float z) {
        return 0.85f * std::sin(0.33f * x + 0.9f * std::sin(0.16f * z)) + 0.45f * std::sin(0.22f * z + 0.15f * x) +
               0.22f * std::sin(0.7f * x - 0.45f * z + 1.f);
    };
    int m = s.addMat(matte(hex(0xA9B6C8)));
    s.add(m, {0, -1, -30}, 70.f, [h](V3 p) { return (p.y - h(p.x, p.z) + 1.6f) * 0.55f; }, 0.f);
    s.lights.push_back({normalize(V3(-0.85f, 0.32f, -0.35f)), V3(2.6f, 2.5f, 2.3f), 0.05f, false});
    classicSky(s, hex(0x5E7391), hex(0xC9D2DE), hex(0x8090A8));
    s.fog = [](V3 c, V3 p) { return mix(c, hex(0xC9D2DE), 1 - std::exp(-std::max(-p.z, 0.f) / 45.f)); };
    s.ambient = 0.6f;
    s.aoDist = 0.8f;
    s.tonemap = 2; s.exposure = 0.85f; s.bloom = 0; s.vignette = 0.1f; s.grain = 0;
    s.sppMin = 4; s.sppMax = 16;
}

void unixSlabs(Scene &s) {
    s.camPos = {0, 0, 16};
    s.fov = 30;
    wallBackdrop(s, -3.0f);
    s.bdAlbedo = [](V3 p) { return hex(0xB9C3D0); };
    for (int k = 0; k < 7; ++k) {
        V3 c(-3.9f + 0.35f * std::sin(k * 1.1f), -3.3f + 1.05f * k, 0.3f * std::sin(k * 0.9f));
        M3 r = eulerInv(10.f + 4.f * std::sin(k * 1.3f), 21.f * k - 50.f, 5.f * std::sin(k * 2.1f));
        int m = s.addMat(matte(k % 3 == 1 ? hex(0x6F9A9A) : (k % 3 == 2 ? hex(0x8D9DB8) : hex(0x7A8CA8))));
        s.add(m, c, 3.0f, [c, r](V3 p) { return sdRoundBox(r * (p - c), V3(2.3f, 0.2f, 1.5f), 0.14f); });
    }
    s.lights.push_back({normalize(V3(-0.5f, 0.7f, 0.5f)), V3(2.4f), 0.05f, false});
    classicSky(s, hex(0x9AA8BC), hex(0xB9C3D0), hex(0x6F7D92));
    s.ambient = 0.7f;
    s.aoDist = 0.8f;
    s.tonemap = 2; s.exposure = 0.9f; s.bloom = 0; s.vignette = 0.15f; s.grain = 0;
    s.sppMin = 4; s.sppMax = 16;
}

void unixRings(Scene &s) {
    s.camPos = {0, 0, 16};
    s.fov = 30;
    wallBackdrop(s, -3.4f);
    s.bdAlbedo = [](V3 p) { return hex(0xB4BFCC); };
    struct Rg { V3 c; V3 rot; float R, r; uint32_t col; };
    for (Rg g : {Rg{{-3.6f, -0.4f, 0}, {72, 0, -20}, 2.4f, 0.34f, 0x7A8CA8}, Rg{{-2.0f, 0.5f, 0.2f}, {15, 55, 10}, 2.1f, 0.3f, 0x6F9A9A},
                 Rg{{-4.6f, 1.3f, -0.6f}, {-30, 20, 75}, 1.7f, 0.26f, 0x93A3BD}}) {
        M3 r = eulerInv(g.rot.x, g.rot.y, g.rot.z);
        int m = s.addMat(matte(hex(g.col)));
        s.add(m, g.c, g.R + g.r, [g, r](V3 p) { return sdTorus(r * (p - g.c), g.R, g.r); });
    }
    s.lights.push_back({normalize(V3(-0.45f, 0.65f, 0.6f)), V3(2.4f), 0.05f, false});
    classicSky(s, hex(0x9AA8BC), hex(0xB4BFCC), hex(0x6F7D92));
    s.ambient = 0.7f;
    s.aoDist = 0.8f;
    s.tonemap = 2; s.exposure = 0.9f; s.bloom = 0; s.vignette = 0.15f; s.grain = 0;
    s.sppMin = 4; s.sppMax = 16;
}

void graySpheres(Scene &s) {
    s.camPos = {0, 1.7f, 12};
    s.camTarget = {-1.2f, -0.4f, -2};
    s.fov = 34;
    s.backdrop = true;
    s.bdPoint = {0, -1.5f, 0};
    s.bdNormal = {0, 1, 0}; s.bdU = {1, 0, 0}; s.bdV = {0, 0, 1};
    s.bdAlbedo = [](V3 p) {
        int cx = (int)std::floor(p.x / 2.2f), cz = (int)std::floor(p.z / 2.2f);
        return ((cx + cz) & 1) ? hex(0x2B7A7A) : hex(0x9CB8B8);
    };
    s.bdGloss = 0.25f; s.bdRough = 0.0f;
    Material chrome = matte(hex(0x202428)); chrome.mirror = hex(0xD6DCE0);
    int ch = s.addMat(chrome);
    Material lac = matte(hex(0x2F8F8F)); lac.mirror = V3(0.06f);
    int teal = s.addMat(lac);
    int glass = s.addMat(glassMat(absorbFor(hex(0xBFE8E8), 2.f), 1.5f, 0.f));
    struct Sp { V3 c; float r; int m; };
    for (Sp sp : {Sp{{-5.6f, 0.1f, -2.6f}, 1.6f, ch}, Sp{{-2.9f, -0.5f, 0.0f}, 1.0f, teal}, Sp{{-0.6f, -0.6f, -4.2f}, 0.9f, glass},
                  Sp{{-4.4f, -1.0f, 2.2f}, 0.5f, ch}, Sp{{-1.5f, -1.15f, 2.4f}, 0.35f, teal}})
        s.add(sp.m, sp.c, sp.r, [sp](V3 p) { return sdSphere(p - sp.c, sp.r); });
    s.lights.push_back({normalize(V3(0.5f, 0.75f, 0.45f)), V3(2.5f), 0.04f, false});
    EnvDef e;
    e.top = hex(0x10245A); e.horizon = hex(0x8FB3C8) * 1.2f; e.bottom = hex(0x404850);
    e.topExp = 0.45f;
    e.boxes.push_back(SoftBox(V3(0.5f, 0.75f, 0.45f), V3(0, 1, 0), 0.25f, 0.25f, V3(6.f), 0.05f, 1.f));
    s.env = makeEnv(e);
    EnvDef a = e; a.boxes.clear();
    s.ambientEnv = [f = makeEnv(a)](V3 d) { return f(d, 0.f); };
    s.fog = [](V3 c, V3 p) { return mix(c, hex(0x8FB3C8) * 1.2f, 1 - std::exp(-std::max(-p.z - 2.f, 0.f) / 30.f)); };
    s.ambient = 0.6f;
    s.aoDist = 0.8f;
    s.tonemap = 2; s.exposure = 0.85f; s.bloom = 0; s.vignette = 0.1f; s.grain = 0;
    s.sppMin = 4; s.sppMax = 16;
}

void grayTiles(Scene &s) {
    s.camPos = {0, 0, 16};
    s.fov = 30;
    wallBackdrop(s, -2.0f);
    s.bdAlbedo = [](V3 p) { return hex(0x86A4B0); };
    const float sp = 1.05f;
    auto cellInfo = [sp](int i, int j, V3 &c, M3 &r, float &sz) {
        float x = i * sp, y = j * sp;
        float t = (x + 7.f) * 0.55f + (y + 4.5f) * 0.45f; // distance from the lower-left corner
        sz = 0.48f * smoothstep(9.5f, 3.f, t);
        float w = std::sin(x * 0.55f + y * 0.35f);
        c = V3(x, y, 0.4f * w);
        r = eulerInv(28.f * std::sin(y * 0.5f + x * 0.2f), 28.f * std::cos(x * 0.45f - y * 0.3f), 0);
    };
    Material tm = matte(hex(0x2B7A7A));
    tm.albedoFn = [sp](V3 p) {
        int i = (int)std::floor(p.x / sp + 0.5f), j = (int)std::floor(p.y / sp + 0.5f);
        uint32_t h = (uint32_t)(i * 73856093) ^ (uint32_t)(j * 19349663);
        int k = (h >> 3) % 4;
        return k == 0 ? hex(0x2B7A7A) : k == 1 ? hex(0xC0C0C0) : k == 2 ? hex(0x1F3F7A) : hex(0x7FA9A9);
    };
    int m = s.addMat(tm);
    // tile centres, rotations and sizes, precomputed for cells -9..9 x -7..7
    struct Cell { V3 c; M3 r; float sz; };
    auto cells = std::make_shared<std::vector<Cell>>();
    for (int j = -7; j <= 7; ++j)
        for (int i = -9; i <= 9; ++i) {
            Cell ce;
            cellInfo(i, j, ce.c, ce.r, ce.sz);
            cells->push_back(ce);
        }
    s.add(m, {-3.5f, -1.8f, 0}, 7.5f, [cells, sp](V3 p) {
        int ci = (int)std::floor(p.x / sp + 0.5f), cj = (int)std::floor(p.y / sp + 0.5f);
        float d = 0.6f;
        for (int dj = -1; dj <= 1; ++dj)
            for (int di = -1; di <= 1; ++di) {
                int i = ci + di, j = cj + dj;
                if (i < -9 || i > 9 || j < -7 || j > 7) continue;
                const Cell &ce = (*cells)[(j + 7) * 19 + (i + 9)];
                if (ce.sz < 0.02f) continue;
                d = std::min(d, sdRoundBox(ce.r * (p - ce.c), V3(ce.sz, ce.sz, 0.07f), 0.06f));
            }
        return d;
    });
    s.lights.push_back({normalize(V3(-0.5f, 0.6f, 0.62f)), V3(2.4f), 0.04f, false});
    classicSky(s, hex(0x9FB0BA), hex(0xC0C8CC), hex(0x50606A));
    s.ambient = 0.7f;
    s.aoDist = 0.6f;
    s.tonemap = 2; s.exposure = 1.15f; s.bloom = 0; s.vignette = 0.2f; s.grain = 0;
    s.sppMin = 4; s.sppMax = 16;
}

void graySwirl(Scene &s) {
    s.camPos = {0, 0, 16};
    s.fov = 30;
    wallBackdrop(s, -3.4f);
    s.bdAlbedo = [](V3 p) {
        float t = smoothstep(-8.f, 8.f, p.y * 0.7f - p.x * 0.5f);
        return mix(hex(0x1F3F6A), hex(0x9DB6C4), t);
    };
    V3 C(-3.4f, 0.2f, 0.f);
    M3 tilt = rotAxis(V3(1, 0.3f, 0), -28.f);
    std::vector<V3> ctrl;
    for (int i = -1; i <= 41; ++i) {
        float t = i / 40.f, ang = 0.4f + t * 2 * PI * 1.55f, r = 4.6f * std::pow(0.36f, t);
        ctrl.push_back(C + tilt * V3(std::cos(ang) * r, std::sin(ang) * r, 0.25f * t));
    }
    Sweep::Profile pf;
    pf.width = [](float t) { return 0.9f * std::pow(0.5f, t); };
    pf.thick = pf.width;
    pf.round = pf.width;
    auto sw = sweep(ctrl, V3(0, 0, 1), pf, 600);
    Material tm = matte(hex(0x2B8A8A)); tm.mirror = V3(0.08f);
    int m = s.addMat(tm);
    V3 tipP = sw->P.back(), tailP = sw->P.front();
    float tipR = sw->W.back(), tailR = sw->W.front();
    s.add(m, sw->bc, sw->br, [sw, tipP, tipR, tailP, tailR](V3 p) {
        return std::min(sw->eval(p) * 0.85f, std::min(length(p - tipP) - tipR, length(p - tailP) - tailR));
    });
    s.lights.push_back({normalize(V3(-0.4f, 0.7f, 0.55f)), V3(2.4f), 0.04f, false});
    EnvDef e;
    e.top = hex(0x9FB0BA); e.horizon = hex(0xC0C8CC); e.bottom = hex(0x50606A);
    e.boxes.push_back(SoftBox(V3(-0.4f, 0.7f, 0.55f), V3(0, 1, 0), 0.3f, 0.3f, V3(5.f), 0.05f, 1.f));
    s.env = makeEnv(e);
    EnvDef a = e; a.boxes.clear();
    s.ambientEnv = [f = makeEnv(a)](V3 d) { return f(d, 0.f); };
    s.ambient = 0.7f;
    s.aoDist = 0.8f;
    s.tonemap = 2; s.exposure = 0.9f; s.bloom = 0; s.vignette = 0.15f; s.grain = 0;
    s.sppMin = 4; s.sppMax = 16;
}

void monoKnot(Scene &s) {
    s.camPos = {0, 0, 16};
    s.fov = 30;
    wallBackdrop(s, -3.6f);
    s.bdAlbedo = [](V3 p) { return V3(0.42f); };
    std::vector<V3> ctrl;
    M3 rot = rotAxis(V3(1, 0.4f, 0.2f), 35.f);
    V3 C(-3.2f, -0.1f, 0);
    const int N = 60;
    for (int i = 0; i < N; ++i) {
        float t = 2 * PI * i / N;
        V3 k(std::sin(t) + 2 * std::sin(2 * t), std::cos(t) - 2 * std::cos(2 * t), -std::sin(3 * t));
        ctrl.push_back(C + rot * (k * 1.05f));
    }
    Sweep::Profile pf;
    pf.width = [](float) { return 0.46f; };
    pf.thick = pf.width;
    pf.round = pf.width;
    auto sw = std::make_shared<Sweep>();
    sw->build(ctrl, V3(0, 0, 1), pf, 700, true);
    sw->buildGrid();
    int m = s.addMat(matte(V3(0.8f)));
    addSweep(s, m, sw, 0.9f);
    s.lights.push_back({normalize(V3(-0.55f, 0.65f, 0.55f)), V3(3.f), 0.03f, false});
    classicSky(s, V3(0.25f), V3(0.3f), V3(0.15f));
    s.ambient = 0.35f;
    s.aoDist = 0.8f;
    s.tonemap = 2; s.exposure = 0.9f; s.bloom = 0; s.vignette = 0.2f; s.grain = 0;
    s.sppMin = 4; s.sppMax = 16;
}

void monoPebbles(Scene &s) {
    s.camPos = {0, 0, 16};
    s.fov = 30;
    wallBackdrop(s, -2.8f);
    s.bdAlbedo = [](V3 p) { return V3(0.32f); };
    struct Pb { V3 c; V3 r; V3 rot; };
    std::vector<Pb> pbs = {{{-5.0f, -2.2f, 0.3f}, {2.5f, 0.85f, 1.8f}, {70, 14, -18}}, {{-2.3f, 0.5f, -0.5f}, {1.7f, 0.62f, 1.25f}, {64, -22, 30}},
                           {{-5.4f, 2.0f, -1.2f}, {1.15f, 0.48f, 0.9f}, {58, 30, 12}}, {{-0.1f, -1.9f, 0.8f}, {0.95f, 0.4f, 0.74f}, {78, 10, -48}},
                           {{-1.2f, 2.95f, -1.4f}, {0.62f, 0.28f, 0.5f}, {60, -35, 20}}, {{1.4f, 1.0f, -0.9f}, {0.45f, 0.21f, 0.37f}, {70, 25, 60}}};
    int m = s.addMat(matte(V3(0.85f)));
    for (const Pb &b : pbs) {
        M3 r = eulerInv(b.rot.x, b.rot.y, b.rot.z);
        V3 c = b.c, rr = b.r;
        s.add(m, c, maxc(rr) * 1.05f, [c, r, rr](V3 p) {
            V3 q = r * (p - c);
            V3 a = vabs(q) / rr;
            float k = std::pow(std::pow(a.x, 2.6f) + std::pow(a.z, 2.6f), 1.f / 2.6f);
            return (std::pow(std::pow(k, 2.2f) + std::pow(a.y, 2.2f), 1.f / 2.2f) - 1.f) * minc(rr) * 0.8f;
        });
    }
    s.lights.push_back({normalize(V3(0.45f, 0.72f, 0.52f)), V3(3.f), 0.05f, false});
    classicSky(s, V3(0.3f), V3(0.35f), V3(0.2f));
    s.ambient = 0.3f;
    s.aoDist = 0.8f;
    s.tonemap = 2; s.exposure = 0.9f; s.bloom = 0; s.vignette = 0.15f; s.grain = 0;
    s.sppMin = 4; s.sppMax = 16;
}

void monoRipple(Scene &s) {
    s.camPos = {0, 6.2f, 14};
    s.camTarget = {-0.8f, -0.6f, 0};
    s.fov = 30;
    V3 c0(-2.6f, 0, -1.2f);
    int m = s.addMat(matte(V3(0.6f)));
    s.add(m, {0, -1, -30}, 60.f, [c0](V3 p) {
        V3 q = p - c0;
        float r = std::sqrt(q.x * q.x + q.z * q.z);
        float amp = 0.16f * std::exp(-r / 6.f) * smoothstep(0.f, 0.9f, r);
        float k = 2.6f;
        float h = amp * std::sin(k * r - 1.2f), dh = amp * k * std::cos(k * r - 1.2f);
        return (p.y - h) / std::sqrt(1 + dh * dh) * 0.9f;
    }, 0.f);
    V3 dc(-2.6f, 1.75f, -1.2f);
    int sm = s.addMat(matte(V3(0.85f)));
    s.add(sm, dc, 0.75f, [dc](V3 p) { return sdSphere(p - dc, 0.66f); });
    s.lights.push_back({normalize(V3(-0.85f, 0.28f, -0.2f)), V3(3.4f), 0.03f, false});
    classicSky(s, V3(0.15f), V3(0.3f), V3(0.1f));
    s.fog = [](V3 c, V3 p) { return mix(c, V3(0.3f), 1 - std::exp(-std::max(-p.z - 4.f, 0.f) / 40.f)); };
    s.ambient = 0.3f;
    s.aoDist = 0.5f;
    s.tonemap = 2; s.exposure = 0.9f; s.bloom = 0; s.vignette = 0.15f; s.grain = 0;
    s.sppMin = 4; s.sppMax = 16;
}

// ================================================================== MODERN AND TECHNOLOGY (0.9.6)
// Pictures for every theme, in two groups: Modern (soft light and colour)
// and Technology. In the classic themes `styler` redraws them in the
// theme's colours.

float hashF2(uint32_t v) {
    uint32_t s = v * 747796405u + 2891336453u;
    uint32_t w = ((s >> ((s >> 28u) + 4u)) ^ s) * 277803737u;
    return (((w >> 22u) ^ w) >> 8) * (1.f / 16777216.f);
}
float hash2(int x, int y, uint32_t seed = 0) {
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return ((h ^ (h >> 16)) & 0xFFFFFF) * (1.f / 16777216.f);
}
// smooth value noise in [0,1]
float vnoise(float x, float y, uint32_t seed = 0) {
    int xi = (int)std::floor(x), yi = (int)std::floor(y);
    float fx = x - xi, fy = y - yi;
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    float a = hash2(xi, yi, seed), b = hash2(xi + 1, yi, seed), c = hash2(xi, yi + 1, seed), d = hash2(xi + 1, yi + 1, seed);
    return mixf(mixf(a, b, fx), mixf(c, d, fx), fy);
}
float fbm(float x, float y, int oct = 4, uint32_t seed = 0) {
    float s = 0, a = 0.5f, n = 0;
    for (int i = 0; i < oct; ++i) { s += a * vnoise(x, y, seed + i * 17); n += a; x = x * 2.03f + 1.7f; y = y * 2.03f - 0.9f; a *= 0.5f; }
    return s / n;
}
// colour ramp through evenly spaced stops
V3 ramp(const std::vector<V3> &c, float t) {
    t = saturate(t) * (c.size() - 1);
    int i = std::min((int)t, (int)c.size() - 2);
    float f = t - i;
    return mix(c[i], c[i + 1], f * f * (3 - 2 * f));
}

// ---------------------------------------------------------------- Dusk
// Sand dunes at sunset: layered crests under a violet sky, the sun low on
// the right, the far dunes melting into warm haze.
void modernDusk(Scene &s) {
    s.camPos = {0, 5.2f, 14};
    s.camTarget = {1.2f, 4.1f, -30};
    s.fov = 30;
    V3 sunDir = normalize(V3(0.2f, 0.05f, -1.f));
    // the sky without the sun: also the colour of the haze
    auto dome = [sunDir](V3 d) {
        float e = d.y;
        std::vector<V3> c = {hex(0xFFD49A) * 1.15f, hex(0xF59060) * 0.95f, hex(0xC24A7E) * 0.62f, hex(0x5C2777) * 0.36f, hex(0x261645) * 0.24f};
        V3 col = ramp(c, std::pow(saturate(e / 0.26f), 0.7f));
        float k = 1 - dot(d, sunDir);
        return col + hex(0xFFC07A) * (0.8f * std::exp(-k / 0.012f) + 0.22f * std::exp(-k / 0.06f));
    };
    auto sky = [sunDir, dome](V3 d, float blur) {
        V3 col = dome(d);
        float r = std::sqrt(std::max(2 * (1 - dot(d, sunDir)), 0.f));
        return col + hex(0xFFF1D6) * (12.f * (1 - smoothstep(0.024f, 0.028f + blur * 0.2f, r)));
    };
    s.env = sky;
    s.ambientEnv = [dome](V3 d) { return dome(d); };
    // dunes: crests with a gentle windward slope and a steep lee, warped;
    // farther rows stand taller
    auto h = [](float x, float z) {
        float u = -z * 0.11f + 0.6f * std::sin(x * 0.09f - z * 0.03f) + 0.25f * std::sin(x * 0.23f + 1.3f);
        float t = fract(u), band = std::floor(u);
        float amp = 1.4f + 0.5f * std::sin(band * 2.1f + x * 0.04f) + std::max(0.f, -z - 10.f) * 0.035f;
        float r = t < 0.7f ? std::pow(t / 0.7f, 1.5f) : std::pow(1 - (t - 0.7f) / 0.3f, 1.8f);
        float rip = 0.02f * std::sin(x * 2.6f + z * 6.f + 0.8f * std::sin(x * 0.7f)) * smoothstep(-2.f, -16.f, z) * (1 - smoothstep(-16.f, -30.f, z));
        return amp * r + rip;
    };
    int m = s.addMat(matte(hex(0xE89A78)));
    s.add(m, {0, -1, -60}, 200.f, [h](V3 p) { return (p.y - h(p.x, p.z)) * 0.3f; }, 0.f);
    s.lights.push_back({sunDir, hex(0xFFB27A) * 4.0f, 0.03f, false});
    V3 cam = s.camPos;
    s.fog = [cam, dome](V3 c, V3 p) {
        V3 d = p - cam;
        float dist = length(d);
        V3 dir = d / dist;
        V3 hz = dome(normalize(V3(dir.x, 0.02f, dir.z)));
        float f = 1 - std::exp(-std::max(dist - 12.f, 0.f) / 55.f);
        return mix(c, hz * 0.95f, f);
    };
    s.tMax = 260.f;
    s.ambient = 0.8f;
    s.aoDist = 1.2f; s.aoStrength = 0.5f;
    s.tonemap = 2; s.exposure = 0.95f;
    s.bloom = 0.06f; s.bloomThreshold = 1.4f; s.bloomRadius = 0.008f;
    s.vignette = 0.18f; s.saturation = 1.05f; s.contrast = 1.05f;
    s.grain = 0.008f;
    s.sppMin = 4; s.sppMax = 24;
}

// ---------------------------------------------------------------- Aurora
// Northern lights over a still lake between dark hills; the lake mirrors them.
V3 auroraSky(V3 d) {
    float el = std::asin(clampf(d.y, -1.f, 1.f));
    float az = std::atan2(d.x, -d.z);
    V3 col = mix(hex(0x0E1E3D) * 0.55f, hex(0x040A1C) * 0.35f, std::pow(saturate(el / 0.9f), 0.6f));
    col += hex(0x1B3D5E) * (0.35f * std::exp(-std::max(el, 0.f) / 0.08f));
    // curtains: (base elevation curve, height, colour low, colour high, strength)
    struct Cur { float b0, a1, f1, p1, a2, f2, p2, hgt, az0, az1, str; V3 lo, hi; };
    static const Cur cur[] = {
        {0.20f, 0.07f, 2.3f, 0.4f, 0.03f, 5.1f, 1.0f, 0.20f, -0.65f, 0.55f, 1.0f, hex(0x34F5A8), hex(0x7C6CF0)},
        {0.30f, 0.06f, 1.7f, 2.2f, 0.025f, 4.3f, 0.3f, 0.16f, -0.55f, 0.40f, 0.55f, hex(0x22D3EE), hex(0xA78BFA)},
        {0.14f, 0.05f, 2.9f, 4.0f, 0.02f, 6.7f, 2.0f, 0.10f, -0.20f, 0.62f, 0.35f, hex(0x5EF0B0), hex(0xF472B6)},
    };
    for (const Cur &c : cur) {
        float b = c.b0 + c.a1 * std::sin(c.f1 * az + c.p1) + c.a2 * std::sin(c.f2 * az + c.p2);
        float span = smoothstep(c.az0 - 0.25f, c.az0 + 0.2f, az) * (1 - smoothstep(c.az1 - 0.2f, c.az1 + 0.25f, az));
        if (span <= 0) continue;
        float y = el - b;
        float lower = std::exp(-sq(std::min(y, 0.f) / 0.012f));
        float upper = y > 0 ? std::exp(-y / (c.hgt * 0.7f)) : 1.f;
        float rays = 0.55f + 0.45f * fbm(az * 38.f, 0.5f * c.p1, 3, 5) * (0.6f + 0.4f * vnoise(az * 9.f, c.p2, 9));
        float k = lower * upper * rays * span * c.str;
        V3 tint = mix(c.lo, c.hi, smoothstep(0.0f, c.hgt * 1.6f, y));
        col += tint * (k * 1.05f);
    }
    // stars: one per cell at most, round and sub-pixel soft
    if (el > 0.02f) {
        const float K = 160.f;
        V3 q = d * K;
        int ix = (int)std::floor(q.x), iy = (int)std::floor(q.y), iz = (int)std::floor(q.z);
        uint32_t hh = (uint32_t)(ix * 73856093) ^ (uint32_t)(iy * 19349663) ^ (uint32_t)(iz * 83492791);
        float hv = hashF2(hh);
        if (hv < 0.16f) {
            V3 c(ix + 0.2f + 0.6f * hashF2(hh ^ 0x55u), iy + 0.2f + 0.6f * hashF2(hh ^ 0x99u), iz + 0.2f + 0.6f * hashF2(hh ^ 0x33u));
            float ang = length(normalize(c) - d);
            float r = 0.00022f + 0.0004f * hashF2(hh ^ 0x77u);
            float br = (0.4f + 3.f * sq(hashF2(hh ^ 0x11u))) * smoothstep(0.02f, 0.25f, el);
            col += mix(hex(0xBFD4FF), hex(0xFFE9C8), hashF2(hh ^ 0x22u)) * (br * std::exp(-sq(ang / r)));
        }
    }
    return col;
}

void modernAurora(Scene &s) {
    s.camPos = {0, 1.1f, 14};
    s.camTarget = {0, 3.1f, -30};
    s.fov = 32;
    s.env = [](V3 d, float) { return auroraSky(d); };
    s.ambientEnv = [](V3 d) { return auroraSky(d) * 0.6f; };
    // the lake
    s.backdrop = true;
    s.bdPoint = {0, 0, 0};
    s.bdNormal = {0, 1, 0}; s.bdU = {1, 0, 0}; s.bdV = {0, 0, 1};
    s.bdAlbedo = [](V3) { return V3(0.02f); };
    s.bdGloss = 1.f; s.bdRough = 0.002f;
    // hills: far mountains, nearer dark shores on both sides
    auto far = [](float x, float z) {
        float m = 4.2f * std::pow(fbm(x * 0.035f + 3.1f, 0.7f, 5, 3), 1.6f) + 1.4f * std::exp(-sq((x + 26.f) / 20.f)) + 1.8f * std::exp(-sq((x - 34.f) / 22.f));
        return m * 2.2f - 0.6f;
    };
    int rock = s.addMat(matte(hex(0x1A2433)));
    s.add(rock, {0, 0, -95}, 140.f, [far](V3 p) {
        float rise = smoothstep(-62.f, -80.f, p.z);
        float d = (p.y + 0.5f - (far(p.x, p.z) + 0.5f) * rise) * 0.45f;
        return std::max(std::max(d, p.z + 62.f), -p.z - 140.f);
    }, 0.f);
    auto shore = [](float x, float z) {
        float side = x < 0 ? smoothstep(-6.f, -16.f, x) : smoothstep(9.f, 19.f, x);
        float trees = 0.35f * std::pow(vnoise(x * 1.9f, z * 1.9f, 7), 2.f) + 0.25f * vnoise(x * 4.1f, z * 4.1f, 8);
        return side * (1.6f + 2.2f * fbm(x * 0.12f, z * 0.12f, 3, 2) + trees) - 0.3f;
    };
    int dark = s.addMat(matte(hex(0x0B1220)));
    s.add(dark, {0, 0, -40}, 60.f, [shore](V3 p) {
        float rise = smoothstep(-16.f, -26.f, p.z) * smoothstep(-70.f, -58.f, p.z);
        float d = (p.y + 0.5f - (shore(p.x, p.z) + 0.5f) * rise) * 0.4f;
        return std::max(std::max(d, p.z + 16.f), -p.z - 70.f);
    }, 0.f);
    V3 cam = s.camPos;
    s.fog = [cam](V3 c, V3 p) {
        float dist = length(p - cam);
        float f = 1 - std::exp(-std::max(dist - 20.f, 0.f) / 140.f);
        return mix(c, hex(0x12284A) * 0.32f, f);
    };
    s.tMax = 220.f;
    s.ambient = 1.0f;
    s.aoDist = 1.5f; s.aoStrength = 0.4f;
    s.tonemap = 0; s.exposure = 1.25f;
    s.bloom = 0.07f; s.bloomThreshold = 0.6f; s.bloomRadius = 0.006f;
    s.vignette = 0.25f; s.saturation = 1.12f;
    s.grain = 0.009f;
    s.sppMin = 4; s.sppMax = 24;
}

// ---------------------------------------------------------------- Paper hills
// Layers of cut paper in pale blues and lilac, each casting a soft shadow
// on the one behind.
void modernPaper(Scene &s) {
    s.camPos = {0, 0, 16};
    s.fov = 30;
    wallBackdrop(s, -0.4f);
    s.bdAlbedo = [](V3 p) { return mix(hex(0xF4FAFF), hex(0xE6F1FC), smoothstep(4.f, -2.f, p.y)) * (0.97f + 0.03f * fbm(p.x * 6.f, p.y * 6.f, 3, 4)); };
    const uint32_t cols[] = {0xDDEFFC, 0xB7DFFA, 0x96C1F7, 0xA9B6F8, 0xC6B5F7, 0xEFB4F5};
    for (int i = 0; i < 6; ++i) {
        float Y = 2.35f - i * 1.08f, z = 0.1f + i * 0.3f;
        float ph = i * 0.9f, a = 0.62f - i * 0.03f;
        auto f = [Y, ph, a, i](float x) {
            return Y + a * std::sin(0.42f * x + ph) + 0.33f * a * std::sin(0.95f * x - 1.3f * ph + 0.5f) + 0.12f * std::sin(2.1f * x + i);
        };
        auto fd = [f](float x) { return (f(x + 0.01f) - f(x - 0.01f)) / 0.02f; };
        V3 col = hex(cols[i]);
        Material m = matte(col);
        m.albedoFn = [col, i](V3 p) {
            float n = fbm(p.x * 9.f, p.y * 9.f, 3, 20 + i) - 0.5f;
            float fib = vnoise(p.x * 40.f, p.y * 3.f, 40 + i) - 0.5f;
            return col * (1.f + 0.05f * n + 0.02f * fib);
        };
        int mi = s.addMat(m);
        s.add(mi, {0, Y - 4.f, z}, 12.f, [f, fd, z](V3 p) {
            float g = fd(p.x);
            float d2 = (p.y - f(p.x)) / std::sqrt(1 + g * g);
            return extrudeRound(d2, p.z - z, 0.014f) * 0.9f;
        }, 0.1f);
    }
    // soft light from the lower front: each layer's shadow rises onto the one behind
    s.lights.push_back({normalize(V3(-0.22f, -0.5f, 0.84f)), V3(1.15f, 1.14f, 1.18f), 0.14f, false});
    s.lights.push_back({normalize(V3(-0.25f, 0.7f, 0.67f)), V3(0.9f, 0.9f, 0.92f), 0.15f, false});
    EnvDef e;
    e.top = hex(0xEAF2FF); e.horizon = hex(0xF7F7FF); e.bottom = hex(0xEFE9F7);
    s.env = makeEnv(e);
    s.ambient = 0.6f;
    s.aoDist = 0.45f; s.aoStrength = 0.6f;
    s.tonemap = 2; s.exposure = 1.0f;
    s.bloom = 0; s.vignette = 0.05f; s.saturation = 1.05f; s.contrast = 1.02f;
    s.grain = 0.006f;
    s.sppMin = 4; s.sppMax = 24;
}

// ---------------------------------------------------------------- Bloom
// A glass flower opening in front of a glowing wall: nine petals, pink to
// violet to cyan, bending the light behind them.
void modernBloom(Scene &s) {
    s.camPos = {0, 0, 16};
    s.fov = 30;
    V3 C(-0.9f, -0.3f, 0.f);
    wallBackdrop(s, -2.2f);
    s.bdAlbedo = [](V3) { return hex(0x8E96C8); };
    s.bdEmit = [C](V3 p) {
        float r2 = sq(p.x - C.x) + sq(p.y - C.y);
        return hex(0x070A22) * 0.9f + hex(0x2B2378) * (1.3f * std::exp(-r2 / 26.f)) + hex(0x9A6CFF) * (1.6f * std::exp(-r2 / 6.f)) +
               hex(0xFF9FE8) * (1.4f * std::exp(-r2 / 2.2f)) + hex(0xFFF0FA) * (3.5f * std::exp(-r2 / 0.45f));
    };
    const uint32_t tints[] = {0xFFB8F2, 0xF0A8FF, 0xC8A8FF, 0xA9B0FF, 0x93C4FF, 0x7FDCFF, 0x80EEF2, 0xB4E4FF, 0xFFB0E0};
    for (int i = 0; i < 9; ++i) {
        float a = (i * 40.f + 12.f) * PI / 180.f;
        V3 dir(std::cos(a), std::sin(a), 0);
        V3 c = C + dir * 1.9f + V3(0, 0, 0.3f + 0.1f * (i % 3));
        V3 side(-dir.y, dir.x, 0);
        M3 rot = rotAxis(side, -26.f);
        V3 L = rot * dir, Wd = side, N = cross(L, Wd);
        int mi = s.addMat(glassMat(absorbFor(hex(tints[i]), 1.6f), 1.48f, 0.04f));
        s.add(mi, c, 2.4f, [c, L, Wd, N](V3 p) {
            V3 q = p - c;
            V3 r(dot(q, Wd), dot(q, L), dot(q, N));
            r.z -= 0.2f * sq(r.y / 1.75f); // cupped towards the viewer
            return sdEllipsoid(r, V3(0.68f, 1.9f, 0.16f)) * 0.8f;
        });
    }
    Material core = matte(hex(0xFFF4FF));
    core.emit = hex(0xFFEFFF) * 6.f;
    int ci = s.addMat(core);
    V3 cc = C + V3(0, 0, 0.7f);
    s.add(ci, cc, 0.4f, [cc](V3 p) { return sdSphere(p - cc, 0.3f); });
    EnvDef e;
    e.top = hex(0x1A1450) * 0.35f; e.horizon = hex(0x241A60) * 0.3f; e.bottom = hex(0x0A0A2A) * 0.2f;
    e.boxes.push_back(SoftBox(V3(-0.5f, 0.6f, 0.62f), V3(0, 1, 0), 0.32f, 0.42f, V3(10.f), 0.04f, 0.5f));
    e.boxes.push_back(SoftBox(V3(-0.88f, 0.05f, 0.45f), V3(0, 1, 0), 0.45f, 1.0f, hex(0xF472D0) * 3.5f, 0.25f, 0.6f, 0.5f));
    e.boxes.push_back(SoftBox(V3(0.88f, -0.05f, 0.45f), V3(0, 1, 0), 0.45f, 1.0f, hex(0x22D3EE) * 3.f, 0.25f, 0.6f, 0.5f));
    e.boxes.push_back(SoftBox(V3(0.05f, 0.95f, 0.25f), V3(0, 0, -1), 1.3f, 0.04f, V3(5.f), 0.015f, 1.f));
    s.env = makeEnv(e);
    EnvDef a = e; a.boxes.clear();
    s.ambientEnv = [f = makeEnv(a)](V3 d) { return f(d, 0.f); };
    s.lights.push_back({normalize(V3(-0.5f, 0.6f, 0.62f)), hex(0xFFE4FF) * 1.2f, 0.03f, false, 0.f});
    s.ambient = 0.5f;
    s.aoDist = 0.8f;
    s.tonemap = 1; s.exposure = 0.5f;
    s.bloom = 0.12f; s.bloomThreshold = 0.9f;
    s.vignette = 0.45f; s.saturation = 1.1f;
    s.sppMin = 8; s.sppMax = 64;
}

// ---------------------------------------------------------------- Tide
// Silk-smooth waves in a warm-to-cool gradient, their crests catching light.
void modernTide(Scene &s) {
    s.camPos = {0, -2.4f, 15.8f};
    s.camTarget = {0, 0.2f, 0};
    s.fov = 30;
    auto g = [](float x) { return 0.6f * std::sin(0.42f * x + 0.8f) + 0.2f * std::sin(0.97f * x - 0.4f); };
    const float lam = 1.2f, A = 0.15f;
    auto h = [g, lam, A](float x, float y) {
        float u = (y - g(x)) / lam;
        float env = 0.7f + 0.3f * std::sin(0.27f * x + 0.45f * y + 1.f);
        return A * env * std::sin(2 * PI * u);
    };
    Material m = matte(V3(0.8f));
    m.albedoFn = [](V3 p) {
        float t = saturate(0.5f + (p.x * 0.6f - p.y * 0.8f) / 12.f);
        static const std::vector<V3> c = {hex(0xFDE38E), hex(0xFDB07E), hex(0xF8848F), hex(0xD07EBE), hex(0x6AAFE6), hex(0x2F95DA)};
        return ramp(c, t);
    };
    m.mirror = V3(0.04f);
    int mi = s.addMat(m);
    s.add(mi, {0, 0, -1}, 40.f, [h](V3 p) { return (p.z - h(p.x, p.y)) * 0.8f; }, 0.f);
    EnvDef e;
    e.top = hex(0xFFF5EA) * 0.9f; e.horizon = hex(0xFFE9E1) * 0.8f; e.bottom = hex(0xD8E8FA) * 0.6f;
    e.boxes.push_back(SoftBox(V3(-0.35f, 0.75f, 0.55f), V3(0, 1, 0), 0.7f, 0.4f, V3(6.f), 0.15f, 0.8f));
    e.boxes.push_back(SoftBox(V3(0.5f, 0.4f, 0.75f), V3(0, 1, 0), 0.35f, 0.7f, hex(0xFFE0D0) * 2.f, 0.2f, 0.8f));
    s.env = makeEnv(e);
    EnvDef a = e; a.boxes.clear();
    s.ambientEnv = [f = makeEnv(a)](V3 d) { return f(d, 0.f); };
    s.lights.push_back({normalize(V3(-0.4f, 0.72f, 0.56f)), V3(1.7f, 1.66f, 1.6f), 0.14f, false});
    s.ambient = 0.85f;
    s.aoDist = 0.4f; s.aoStrength = 0.35f;
    s.tonemap = 2; s.exposure = 1.0f;
    s.bloom = 0.03f; s.bloomThreshold = 1.2f;
    s.vignette = 0.1f; s.saturation = 1.1f; s.contrast = 1.03f;
    s.grain = 0.006f;
    s.sppMin = 4; s.sppMax = 24;
}

// ---------------------------------------------------------------- Prism
// A beam of white light grazes a dark wall, passes through a glass prism and
// leaves as a spectrum (real dispersion: photons traced through the glass).
void modernPrism(Scene &s) {
    s.camPos = {0, 0, 16};
    s.fov = 30;
    const float wallZ = -0.7f;
    wallBackdrop(s, wallZ);
    s.bdAlbedo = [](V3) { return V3(0.55f); };
    s.bdEmit = [](V3 p) {
        float r2 = sq(p.x + 1.2f) + sq(p.y - 0.2f) * 1.4f;
        return hex(0x070B16) * 0.5f + hex(0x16203A) * (0.35f * std::exp(-r2 / 30.f));
    };
    // the prism: an equilateral triangle, rounded edges, standing out from the wall
    V3 P(-1.5f, 0.35f, wallZ + 0.75f);
    const float side = 2.7f, depth = 0.75f, turn = 0.f;
    float ri = side / (2 * std::sqrt(3.f)); // inradius
    M3 rz = rotAxis(V3(0, 0, 1), -turn);
    Material pm = glassMat(absorbFor(hex(0xF2F8FF), 4.f), 1.5f, 0.2f);
    pm.photonReflect = 0.15f;
    int glass = s.addMat(pm);
    s.add(glass, P, side * 0.62f + depth, [P, rz, ri, depth](V3 p) {
        V3 q = rz * (p - P);
        // triangle sdf (apex up)
        const float k = std::sqrt(3.f);
        float x = std::fabs(q.x), y = q.y + ri * 0.f;
        float d1 = -y - ri;                       // base
        float d2 = (k * x + y) * 0.5f - ri;       // sloped sides
        float d2d = std::max(d1, d2);
        float r = 0.06f;
        return extrudeRound(d2d + r, q.z, depth) * 0.95f - 0.0f;
    });
    // the beam: a sheet of light perpendicular to the wall, travelling right and
    // slowly towards the wall, so it draws a line where it grazes it
    const float alpha = 4.5f * PI / 180.f;
    float up = 21.f * PI / 180.f;
    V3 D = normalize(V3(std::cos(up) * std::cos(alpha), std::sin(up) * std::cos(alpha), -std::sin(alpha)));
    V3 wallN(0, 0, 1);
    V3 Sn = normalize(cross(D, wallN));
    V3 Uh = normalize(cross(Sn, D));
    if (dot(Uh, wallN) < 0) Uh = -Uh;
    // where the beam meets the prism's left face, on the wall
    V3 A = P + rz * V3(-0.62f, -0.15f, 0) - V3(0, 0, P.z - wallZ);
    const float w = 0.045f, H = depth * 2 * std::cos(alpha) * 0.98f;
    Light L;
    L.dir = -D;
    L.col = V3(26.f);
    L.angle = 0.002f;
    L.caustics = true;
    L.mask = [A, Sn, Uh, w, H](V3 p) {
        float dn = std::fabs(dot(p - A, Sn)), u = dot(p - A, Uh);
        return (1 - smoothstep(w * 0.55f, w, dn)) * (1 - smoothstep(H - 0.04f, H, u));
    };
    L.emitAt = [A, Sn, Uh, D, w, H](float a, float b) { return A - D * 12.f + Uh * (a * H) + Sn * ((b * 2 - 1) * w * 0.8f); };
    L.emitArea = H * 2 * w * 0.8f;
    s.lights.push_back(L);
    EnvDef e;
    e.top = hex(0x16223E) * 0.5f; e.horizon = hex(0x0E1A30) * 0.35f; e.bottom = hex(0x05080F) * 0.15f;
    e.boxes.push_back(SoftBox(V3(-0.45f, 0.7f, 0.55f), V3(0, 1, 0), 0.3f, 0.45f, V3(9.f), 0.03f, 0.4f));
    e.boxes.push_back(SoftBox(V3(0.1f, 0.9f, 0.4f), V3(0, 0, -1), 0.9f, 0.06f, V3(6.f), 0.02f, 1.f));
    e.boxes.push_back(SoftBox(V3(0.8f, 0.1f, 0.6f), V3(0, 1, 0), 0.05f, 1.1f, V3(4.f), 0.01f, 1.f));
    e.boxes.push_back(SoftBox(V3(-0.9f, -0.2f, 0.4f), V3(0, 1, 0), 0.08f, 0.9f, hex(0x9DB8FF) * 2.f, 0.02f, 1.f));
    s.env = makeEnv(e);
    EnvDef a = e; a.boxes.clear();
    s.ambientEnv = [f = makeEnv(a)](V3 d) { return f(d, 0.f); };
    s.ambient = 0.5f;
    s.aoDist = 0.6f;
    s.photons = 60000000;
    s.causticBlur = 1.0f;
    s.causticRegion[0] = -8; s.causticRegion[1] = 8; s.causticRegion[2] = -5; s.causticRegion[3] = 5;
    s.tonemap = 0; s.exposure = 0.9f;
    s.bloom = 0.1f; s.bloomThreshold = 0.8f; s.bloomRadius = 0.005f;
    s.vignette = 0.35f; s.saturation = 1.15f;
    s.grain = 0.008f;
    s.sppMin = 8; s.sppMax = 64;
}

// ---------------------------------------------------------------- Circuit
// A chip on a dark green board, close up: traces lead away from its pins,
// some of them carrying light.
struct Seg2 { float ax, ay, bx, by, w; int kind; float phase; };
struct SegGrid {
    float x0, y0, cell; int nx, ny;
    std::vector<std::vector<int>> cells;
    std::vector<Seg2> segs;
    void build(float X0, float Y0, float X1, float Y1, float c) {
        x0 = X0; y0 = Y0; cell = c;
        nx = int((X1 - X0) / c) + 1; ny = int((Y1 - Y0) / c) + 1;
        cells.assign((size_t)nx * ny, {});
        for (int i = 0; i < (int)segs.size(); ++i) {
            const Seg2 &g = segs[i];
            float r = g.w + 0.08f;
            int cx0 = std::max(0, int((std::min(g.ax, g.bx) - r - x0) / c)), cx1 = std::min(nx - 1, int((std::max(g.ax, g.bx) + r - x0) / c));
            int cy0 = std::max(0, int((std::min(g.ay, g.by) - r - y0) / c)), cy1 = std::min(ny - 1, int((std::max(g.ay, g.by) + r - y0) / c));
            for (int y = cy0; y <= cy1; ++y)
                for (int x = cx0; x <= cx1; ++x) cells[(size_t)y * nx + x].push_back(i);
        }
    }
    // nearest segment: signed distance to its edge, which, and where along it
    float query(float px, float py, int &which, float &along) const {
        which = -1; along = 0;
        int cx = int((px - x0) / cell), cy = int((py - y0) / cell);
        if (cx < 0 || cy < 0 || cx >= nx || cy >= ny) return 1e9f;
        float best = 1e9f;
        for (int i : cells[(size_t)cy * nx + cx]) {
            const Seg2 &g = segs[i];
            float dx = g.bx - g.ax, dy = g.by - g.ay;
            float l2 = dx * dx + dy * dy;
            float t = l2 > 0 ? saturate(((px - g.ax) * dx + (py - g.ay) * dy) / l2) : 0.f;
            float d = std::sqrt(sq(px - g.ax - dx * t) + sq(py - g.ay - dy * t)) - g.w;
            if (d < best) { best = d; which = i; along = t * std::sqrt(l2); }
        }
        return best;
    }
};

void techCircuit(Scene &s) {
    s.camPos = {1.0f, -8.4f, 11.5f};
    s.camTarget = {-0.6f, 0.4f, 0};
    s.fov = 30;
    s.aperture = 0.24f;
    s.focusDist = length(s.camTarget - s.camPos) - 0.4f;
    s.backdrop = true;
    s.bdPoint = {0, 0, 0};
    s.bdNormal = {0, 0, 1}; s.bdU = {1, 0, 0}; s.bdV = {0, 1, 0};
    V3 chipC(-1.2f, 0.9f, 0.f);
    const float chipW = 1.35f;
    // traces: from each pin outwards, then a 45-degree turn, then on; and a
    // few long buses across the board
    auto grid = std::make_shared<SegGrid>();
    uint32_t seed = 11;
    auto rnd = [&seed]() { seed = seed * 1664525u + 1013904223u; return ((seed >> 8) & 0xFFFFFF) / 16777216.f; };
    const int pins = 11;
    for (int side = 0; side < 4; ++side) {
        V3 out = side == 0 ? V3(1, 0, 0) : side == 1 ? V3(0, 1, 0) : side == 2 ? V3(-1, 0, 0) : V3(0, -1, 0);
        V3 along(-out.y, out.x, 0);
        for (int k = 0; k < pins; ++k) {
            float t = (k - (pins - 1) * 0.5f) * 0.2f;
            V3 p = chipC + out * (chipW + 0.28f) + along * t;
            float l1 = 0.35f + 1.6f * rnd();
            int turnDir = t > 0.05f ? 1 : t < -0.05f ? -1 : 0;
            V3 q = p + out * l1;
            int kind = rnd() < 0.28f ? (rnd() < 0.3f ? 2 : 1) : 0;
            float ph = rnd() * 10.f, w = 0.028f + 0.01f * (k % 3 == 0);
            grid->segs.push_back({p.x, p.y, q.x, q.y, w, kind, ph});
            V3 d2 = normalize(out + along * (float)turnDir);
            float l2 = 0.4f + 2.2f * rnd();
            V3 r = q + d2 * l2;
            grid->segs.push_back({q.x, q.y, r.x, r.y, w, kind, ph + l1});
            float l3 = 1.0f + 4.5f * rnd();
            V3 e = r + out * l3;
            grid->segs.push_back({r.x, r.y, e.x, e.y, w, kind, ph + l1 + l2});
            // a via at the end
            grid->segs.push_back({e.x, e.y, e.x, e.y, 0.075f, 3, 0.f});
        }
    }
    for (int i = 0; i < 34; ++i) {
        float x = -12.f + 24.f * rnd(), y = -9.f + 16.f * rnd();
        if (std::fabs(x - chipC.x) < 3.2f && std::fabs(y - chipC.y) < 3.2f) continue;
        float ang = (rnd() < 0.5f ? 0.f : 0.5f * PI) + (rnd() < 0.3f ? 0.25f * PI : 0.f);
        V3 d(std::cos(ang), std::sin(ang), 0);
        float l = 1.f + 5.f * rnd();
        int kind = rnd() < 0.18f ? 1 : 0;
        for (int b = 0; b < 3; ++b) {
            float o = (b - 1) * 0.16f;
            V3 a = V3(x, y, 0) + V3(-d.y, d.x, 0) * o, e = a + d * l;
            grid->segs.push_back({a.x, a.y, e.x, e.y, 0.026f, kind, rnd() * 10.f});
        }
    }
    grid->build(-16.f, -14.f, 16.f, 14.f, 0.25f);
    s.bdAlbedo = [grid, chipC](V3 p) {
        int w; float al;
        float d = grid->query(p.x, p.y, w, al);
        V3 mask = hex(0x0D3B2B) * (0.9f + 0.15f * fbm(p.x * 3.f, p.y * 3.f, 3, 3));
        if (w < 0) return mask;
        const Seg2 &g = grid->segs[w];
        V3 trace = g.kind == 3 ? hex(0xC9A35A) : hex(0x1E6B4C);
        float a = 1 - smoothstep(-0.006f, 0.006f, d);
        // the pads by the chip are bare copper
        return mix(mask, trace, a);
    };
    s.bdEmit = [grid](V3 p) {
        int w; float al;
        float d = grid->query(p.x, p.y, w, al);
        if (w < 0) return V3(0);
        const Seg2 &g = grid->segs[w];
        if (g.kind != 1 && g.kind != 2) return V3(0);
        V3 col = g.kind == 2 ? hex(0xFCC94D) : hex(0x34E8A0);
        float pulse = 0.25f + 0.75f * smoothstep(0.55f, 0.95f, 0.5f + 0.5f * std::sin((al + g.phase) * 1.3f));
        float core = 1 - smoothstep(-0.004f, 0.004f, d);
        float halo = std::exp(-std::max(d, 0.f) / 0.05f) * 0.25f;
        return col * ((core * 2.4f + halo) * pulse);
    };
    s.bdGloss = 0.35f; s.bdRough = 0.05f;
    // the chip, its pins, and some small parts
    Material body = matte(hex(0x15181D));
    body.mirror = V3(0.04f);
    body.albedoFn = [chipC](V3 p) {
        float r = length(V3(p.x - chipC.x + 0.75f, p.y - chipC.y + 0.75f, 0));
        return r < 0.11f && r > 0.07f ? hex(0x30353D) : hex(0x15181D);
    };
    int bm = s.addMat(body);
    s.add(bm, chipC + V3(0, 0, 0.16f), 2.2f, [chipC, chipW](V3 p) { return sdRoundBox(p - chipC - V3(0, 0, 0.16f), V3(chipW, chipW, 0.16f), 0.04f); });
    Material pin = matte(hex(0x8A8F96));
    pin.mirror = hex(0xC9CDD2) * 0.7f;
    int pm = s.addMat(pin);
    s.add(pm, chipC, chipW + 0.6f, [chipC, chipW](V3 p) {
        V3 q = p - chipC;
        float best = 1e9f;
        for (int side = 0; side < 2; ++side) {
            float a = side == 0 ? q.x : q.y, b = side == 0 ? q.y : q.x;
            float aa = std::fabs(a) - (chipW + 0.14f);
            float bb = b / 0.2f;
            float k = std::round(bb);
            if (k > 5) k = 5;
            if (k < -5) k = -5;
            float bl = b - k * 0.2f;
            float d = sdRoundBox(V3(aa, bl, q.z - 0.05f), V3(0.16f, 0.045f, 0.03f), 0.012f);
            best = std::min(best, d);
        }
        return best;
    });
    struct Part { V3 c; float ang; V3 size; };
    std::vector<Part> parts = {{{1.6f, 1.9f, 0}, 0, {0.22f, 0.11f, 0.08f}}, {{1.7f, 1.4f, 0}, 0, {0.22f, 0.11f, 0.08f}},
                               {{-3.9f, 1.1f, 0}, 90, {0.22f, 0.11f, 0.08f}}, {{-4.3f, 1.1f, 0}, 90, {0.22f, 0.11f, 0.08f}},
                               {{0.4f, -1.7f, 0}, 0, {0.3f, 0.15f, 0.12f}}, {{-2.6f, -1.6f, 0}, 0, {0.16f, 0.08f, 0.07f}},
                               {{2.9f, -0.5f, 0}, 90, {0.3f, 0.15f, 0.12f}}, {{-1.0f, 3.6f, 0}, 0, {0.22f, 0.11f, 0.08f}}};
    Material cer = matte(hex(0x6B5A44));
    int cm = s.addMat(cer);
    Material cap = matte(hex(0xA7ABB0));
    cap.mirror = V3(0.45f);
    int capm = s.addMat(cap);
    for (const Part &pt : parts) {
        M3 r = rotAxis(V3(0, 0, 1), -pt.ang);
        V3 c = pt.c + V3(0, 0, pt.size.z), sz = pt.size;
        s.add(cm, c, length(sz) + 0.05f, [c, r, sz](V3 p) { return sdRoundBox(r * (p - c), V3(sz.x * 0.62f, sz.y, sz.z), 0.02f); });
        s.add(capm, c, length(sz) + 0.05f, [c, r, sz](V3 p) {
            V3 q = r * (p - c);
            q.x = std::fabs(q.x) - sz.x * 0.82f;
            return sdRoundBox(q, V3(sz.x * 0.2f, sz.y * 1.02f, sz.z * 1.02f), 0.02f);
        });
    }
    s.lights.push_back({normalize(V3(-0.5f, 0.55f, 0.65f)), V3(2.2f, 2.25f, 2.3f), 0.05f, false});
    s.lights.push_back({normalize(V3(0.7f, -0.2f, 0.6f)), hex(0x7FE6C0) * 0.5f, 0.1f, false});
    EnvDef e;
    e.top = hex(0x0E2A22) * 0.5f; e.horizon = hex(0x123A30) * 0.4f; e.bottom = hex(0x05110D) * 0.2f;
    e.boxes.push_back(SoftBox(V3(-0.5f, 0.55f, 0.65f), V3(0, 1, 0), 0.5f, 0.35f, V3(5.f), 0.1f, 0.8f));
    s.env = makeEnv(e);
    EnvDef a = e; a.boxes.clear();
    s.ambientEnv = [f = makeEnv(a)](V3 d) { return f(d, 0.f); };
    V3 cam = s.camPos;
    s.fog = [cam](V3 c, V3 p) {
        float f = 1 - std::exp(-std::max(length(p - cam) - 16.f, 0.f) / 18.f);
        return mix(c, hex(0x03140F) * 0.4f, f);
    };
    s.ambient = 0.7f;
    s.aoDist = 0.3f; s.aoStrength = 0.8f;
    s.tonemap = 0; s.exposure = 1.05f;
    s.bloom = 0.1f; s.bloomThreshold = 0.7f; s.bloomRadius = 0.004f;
    s.vignette = 0.35f; s.saturation = 1.1f;
    s.grain = 0.008f;
    s.sppMin = 8; s.sppMax = 48;
}

// ---------------------------------------------------------------- Wafer
// A silicon wafer, tilted to a soft light: a mirror in rainbow colours,
// ruled into chips.
void techWafer(Scene &s) {
    s.camPos = {0, 0, 16};
    s.fov = 30;
    V3 C(0.9f, 0.05f, 0.f);
    const float R = 3.45f;
    V3 nW = normalize(V3(-0.22f, 0.6f, 0.77f));         // the wafer's face
    V3 uW = normalize(cross(V3(0, 0, 1), nW) * -1.f);    // across
    uW = normalize(uW - nW * dot(uW, nW));
    V3 wW = cross(uW, nW);
    // rotate the die grid a little within the wafer
    const float g = 0.26f;
    V3 uG = uW * std::cos(g) + wW * std::sin(g), wG = cross(uG, nW);
    Material m = matte(hex(0x15171C));
    auto local = [C, uG, nW, wG](V3 p) { V3 q = p - C; return V3(dot(q, uG), dot(q, nW), dot(q, wG)); };
    m.albedoFn = [local](V3 p) {
        V3 q = local(p);
        const float die = 0.36f;
        float u = q.x / die, v = q.z / die;
        float fu = std::fabs(fract(u) - 0.5f), fv = std::fabs(fract(v) - 0.5f);
        float line = std::max(smoothstep(0.46f, 0.475f, fu), smoothstep(0.46f, 0.475f, fv));
        return mix(hex(0x0C0E14), hex(0x2A2F38), line);
    };
    m.mirrorFn = [local, R](V3 p) {
        V3 q = local(p);
        const float die = 0.36f;
        float u = q.x / die, v = q.z / die;
        float fu = std::fabs(fract(u) - 0.5f), fv = std::fabs(fract(v) - 0.5f);
        float line = std::max(smoothstep(0.46f, 0.475f, fu), smoothstep(0.46f, 0.475f, fv));
        // inside each chip: a finer pattern of blocks
        float bu = fract(u * 3.f), bv = fract(v * 4.f);
        float block = (bu > 0.12f && bu < 0.88f && bv > 0.15f && bv < 0.85f) ? 1.f : 0.f;
        float t = saturate(0.5f + (q.x * 0.55f + q.z * 0.35f) / (2.2f * R));
        static const std::vector<V3> c = {hex(0xA78BFA), hex(0x60A5FA), hex(0x34D399), hex(0xFBBF24), hex(0xF472B6)};
        V3 film = ramp(c, t + 0.06f * std::sin(q.x * 1.7f + q.z * 0.9f));
        V3 refl = film * (0.78f + 0.14f * block);
        float edgeDies = smoothstep(R - 0.1f, R - 0.2f, length(V3(q.x, 0, q.z)));
        refl = mix(V3(0.3f, 0.32f, 0.38f), refl, edgeDies);
        return mix(refl, V3(0.1f), line * edgeDies);
    };
    int mi = s.addMat(m);
    s.add(mi, C, R + 0.2f, [local, R](V3 p) {
        V3 q = local(p);
        float d = sdRoundCyl(q, R, 0.035f, 0.05f);
        // the flat
        d = std::max(d, -(q.z + R * 0.965f));
        return d;
    }, 0.1f);
    s.lights.push_back({normalize(V3(-0.3f, 0.7f, 0.6f)), V3(1.2f), 0.05f, false});
    EnvDef e;
    e.top = hex(0x0E1530) * 0.3f; e.horizon = hex(0x0A1024) * 0.2f; e.bottom = hex(0x04060E) * 0.1f;
    e.up = normalize(V3(0, 1, 0.4f));
    e.glows.push_back({normalize(V3(0.07f, 0.03f, -1.f)), 0.03f, hex(0x26306A) * 0.5f});
    V3 rdir = normalize(reflect(normalize(C - s.camPos), nW));
    // a long soft light whose reflection crosses the wafer as a sheen, and a dim
    // wide one so the rest of the mirror isn't black
    e.boxes.push_back(SoftBox(normalize(rdir + V3(-0.02f, 0.015f, 0)), normalize(V3(0.55f, 1, 0)), 0.8f, 0.035f, V3(3.f), 0.05f, 0.9f, 0.4f));
    e.boxes.push_back(SoftBox(rdir, V3(0, 1, 0), 0.9f, 0.7f, V3(0.55f), 0.3f, 0.9f, 0.5f));
    e.boxes.push_back(SoftBox(V3(-0.6f, 0.5f, 0.6f), V3(0, 1, 0), 0.25f, 0.25f, V3(5.f), 0.05f, 0.9f));
    s.env = makeEnv(e);
    EnvDef a = e; a.boxes.clear();
    s.ambientEnv = [f = makeEnv(a)](V3 d) { return f(d, 0.f); };
    s.ambient = 0.6f;
    s.aoDist = 0.5f;
    s.tonemap = 0; s.exposure = 1.0f;
    s.bloom = 0.05f; s.bloomThreshold = 1.0f;
    s.vignette = 0.35f; s.saturation = 1.05f;
    s.grain = 0.008f;
    s.sppMin = 8; s.sppMax = 48;
}

// ---------------------------------------------------------------- Contours
// A relief map of two hills, seen at a slant, with glowing contour lines.
void techContours(Scene &s) {
    s.camPos = {0.5f, -10.5f, 10.5f};
    s.camTarget = {0.2f, 0.4f, 0.4f};
    s.fov = 30;
    auto h = [](float x, float y) {
        float a = 2.3f * std::exp(-(sq(x + 2.7f) * 0.8f + sq(y - 1.0f) * 1.0f) / 5.5f);
        float b = 1.7f * std::exp(-(sq(x - 3.0f) * 1.0f + sq(y + 1.3f) * 0.75f) / 4.2f);
        float c = 0.7f * std::exp(-(sq(x - 0.4f) + sq(y - 3.4f)) / 3.f);
        float n = 0.45f * (fbm(x * 0.32f + 4.f, y * 0.32f - 2.f, 4, 31) - 0.5f);
        return a + b + c + n;
    };
    Material m = matte(hex(0x173640));
    const float dz = 0.16f;
    m.emitFn = [h, dz](V3 p) {
        float e = 0.01f;
        float gx = (h(p.x + e, p.y) - h(p.x - e, p.y)) / (2 * e), gy = (h(p.x, p.y + e) - h(p.x, p.y - e)) / (2 * e);
        float g = std::sqrt(gx * gx + gy * gy) + 0.02f;
        float z = h(p.x, p.y) / dz;
        float k = std::round(z);
        float dist = std::fabs(z - k) * dz / g;
        bool major = ((int)k % 5) == 0;
        float w = major ? 0.014f : 0.008f;
        float line = 1 - smoothstep(w * 0.5f, w, dist);
        float glow = std::exp(-dist / 0.05f) * (major ? 0.25f : 0.1f);
        return hex(0x5EEAD4) * ((line * (major ? 2.2f : 1.1f) + glow));
    };
    int mi = s.addMat(m);
    s.add(mi, {0, 0, 0}, 60.f, [h](V3 p) { return (p.z - h(p.x, p.y)) * 0.6f; }, 0.f);
    s.lights.push_back({normalize(V3(-0.75f, 0.35f, 0.5f)), V3(1.5f, 1.6f, 1.7f), 0.06f, false});
    EnvDef e;
    e.top = hex(0x16384A) * 0.6f; e.horizon = hex(0x0F2733) * 0.4f; e.bottom = hex(0x061218) * 0.2f;
    e.up = V3(0, 0, 1);
    s.env = makeEnv(e);
    V3 cam = s.camPos;
    s.fog = [cam](V3 c, V3 p) {
        float f = 1 - std::exp(-std::max(length(p - cam) - 15.f, 0.f) / 14.f);
        return mix(c, hex(0x0A1E28) * 0.5f, f);
    };
    s.aperture = 0.08f;
    s.focusDist = length(s.camTarget - s.camPos);
    s.ambient = 0.6f;
    s.aoDist = 0.6f; s.aoStrength = 0.5f;
    s.tonemap = 0; s.exposure = 1.0f;
    s.bloom = 0.08f; s.bloomThreshold = 0.6f; s.bloomRadius = 0.004f;
    s.vignette = 0.3f; s.saturation = 1.05f;
    s.grain = 0.008f;
    s.sppMin = 6; s.sppMax = 32;
}

// ---------------------------------------------------------------- Signal
// Three waves of light, like on an oscilloscope, standing over a dark glossy
// floor ruled in a grid, which mirrors them.
void techSignal(Scene &s) {
    s.camPos = {0, 1.6f, 15};
    s.camTarget = {-0.3f, 0.5f, 0};
    s.fov = 30;
    s.backdrop = true;
    s.bdPoint = {0, -1.7f, 0};
    s.bdNormal = {0, 1, 0}; s.bdU = {1, 0, 0}; s.bdV = {0, 0, 1};
    struct Wave { float amp, f, ph, z, y0, r; V3 col; };
    static const Wave waves[] = {{1.25f, 1.05f, 0.f, -0.8f, 0.6f, 0.035f, hex(0x38BDF8)},
                                 {0.7f, 1.75f, 1.f, 0.4f, 0.55f, 0.03f, hex(0xF472B6)},
                                 {1.7f, 0.55f, 2.f, 1.4f, 0.5f, 0.032f, hex(0xA3E635)}};
    auto yAt = [](const Wave &w, float x) {
        float env = std::exp(-sq((x + 0.6f) / 4.2f));
        return w.y0 + w.amp * std::sin(w.f * x + w.ph) * env;
    };
    s.bdAlbedo = [](V3) { return hex(0x0A1628) * 0.6f; };
    s.bdEmit = [](V3 p) {
        // grid lines, fading with distance
        float gx = std::fabs(fract(p.x / 1.0f + 0.5f) - 0.5f), gz = std::fabs(fract(p.z / 1.0f + 0.5f) - 0.5f);
        float line = std::max(1 - smoothstep(0.008f, 0.02f, gx), 1 - smoothstep(0.008f, 0.02f, gz));
        float fade = std::exp(-std::max(-p.z, 0.f) / 25.f);
        return hex(0x1E4A7A) * (0.55f * line * fade);
    };
    s.bdGloss = 0.9f; s.bdRough = 0.005f;
    for (const Wave &w : waves) {
        Material m = matte(V3(0.05f));
        m.emit = w.col * 6.f;
        int mi = s.addMat(m);
        Wave wv = w;
        s.add(mi, {-0.6f, w.y0, w.z}, 11.f, [wv, yAt](V3 p) {
            float y = yAt(wv, p.x);
            float e = 0.01f;
            float dy = (yAt(wv, p.x + e) - yAt(wv, p.x - e)) / (2 * e);
            float dd = std::sqrt(sq((p.y - y) / std::sqrt(1 + dy * dy)) + sq(p.z - wv.z)) - wv.r;
            float ends = std::fabs(p.x + 0.6f) - 9.f;
            return std::max(dd, ends) * 0.85f;
        }, 0.2f);
    }
    EnvDef e;
    e.top = hex(0x071426) * 0.35f; e.horizon = hex(0x0B2140) * 0.45f; e.bottom = hex(0x040A14) * 0.2f;
    s.env = makeEnv(e);
    V3 cam = s.camPos;
    s.fog = [cam](V3 c, V3 p) {
        float f = 1 - std::exp(-std::max(length(p - cam) - 18.f, 0.f) / 30.f);
        return mix(c, hex(0x0B2140) * 0.45f, f);
    };
    s.ambient = 0.5f;
    s.aoDist = 0.3f;
    s.tonemap = 0; s.exposure = 1.0f;
    s.bloom = 0.16f; s.bloomThreshold = 0.6f; s.bloomRadius = 0.005f;
    s.vignette = 0.3f; s.saturation = 1.1f;
    s.grain = 0.008f;
    s.sppMin = 6; s.sppMax = 32;
}

} // namespace

void registerScenes(std::vector<std::pair<std::string, SceneFn>> &out) {
    out.push_back({"frosted-veil", frostedVeil});
    out.push_back({"frosted-pebbles", frostedPebbles});
    out.push_back({"frosted-cascade", frostedCascade});
    out.push_back({"glass-orbs", glassOrbs});
    out.push_back({"glass-ribbon", glassRibbon});
    out.push_back({"glass-liquid", glassLiquid});
    out.push_back({"gel-droplets", gelDroplets});
    out.push_back({"gel-swirl", gelSwirl});
    out.push_back({"gel-ripple", gelRipple});
    out.push_back({"unix-dunes", unixDunes});
    out.push_back({"unix-slabs", unixSlabs});
    out.push_back({"unix-rings", unixRings});
    out.push_back({"gray-spheres", graySpheres});
    out.push_back({"gray-tiles", grayTiles});
    out.push_back({"gray-swirl", graySwirl});
    out.push_back({"mono-knot", monoKnot});
    out.push_back({"mono-pebbles", monoPebbles});
    out.push_back({"mono-ripple", monoRipple});
    // Modern and Technology (0.9.6): for every theme
    out.push_back({"dusk", modernDusk});
    out.push_back({"aurora", modernAurora});
    out.push_back({"paper-hills", modernPaper});
    out.push_back({"bloom", modernBloom});
    out.push_back({"tide", modernTide});
    out.push_back({"prism", modernPrism});
    out.push_back({"circuit", techCircuit});
    out.push_back({"wafer", techWafer});
    out.push_back({"contours", techContours});
    out.push_back({"signal", techSignal});
}

} // namespace wr
