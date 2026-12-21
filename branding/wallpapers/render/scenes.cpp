// The nine Zirah wallpapers. Units are arbitrary; with the default camera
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
}

} // namespace wr
