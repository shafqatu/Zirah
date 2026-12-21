// Scene description for the Zirah wallpaper renderer.
#pragma once
#include "geom.h"
#include <string>

namespace wr {

enum class MType { Diffuse, Dielectric };

struct Material {
    MType type = MType::Diffuse;
    V3 albedo{0.8f};
    // dielectric
    float ior = 1.5f;
    float dispersion = 0.f;  // IOR spread between red and blue ends
    V3 absorb{0.f};          // Beer-Lambert absorption per world unit
    V3 scatter{0.f};         // volume scattering per world unit (glow)
    V3 glowAmbient{0.f};     // constant in-scattered light (fakes multiple scattering)
    std::function<V3(V3)> glowFn; // optional: in-scattered light by position (overrides glowAmbient)
    float rough = 0.f;       // surface roughness (radians of microfacet tilt), frosted
    float specMul = 1.f;     // reflection multiplier
    float photonReflect = 1.f; // share of photons reflected off the outside (less: no stray reflected beams)
    V3 shadowTint{0.f};      // shadow colour when the light has no caustics
    V3 emit{0.f};            // emission (diffuse only)
    V3 mirror{0.f};          // mirror reflectance (diffuse only): chrome / lacquer
    std::function<V3(V3)> albedoFn; // optional albedo by position (diffuse only)
    std::function<V3(V3)> emitFn;   // optional emission by position (diffuse only; overrides emit)
    std::function<V3(V3)> mirrorFn; // optional mirror reflectance by position (diffuse only; overrides mirror)
};

struct Light {
    V3 dir;            // towards the light
    V3 col;            // radiance-like intensity (diffuse gets albedo*col*cos)
    float angle = 0.05f; // angular radius (radians) -> shadow softness
    bool caustics = true;
    float direct = 1.f; // scales direct diffuse light only (photons keep full power)
    // A beam instead of light everywhere: direct light is multiplied by mask(p),
    // and photons start at emitAt(u, v) (u, v in [0,1), upstream of the glass)
    // instead of the disc around the glass; emitArea is that region's area
    // seen along the light.
    std::function<float(V3)> mask;
    std::function<V3(float, float)> emitAt;
    float emitArea = 0.f;
};

struct Obj {
    std::function<float(V3)> f;
    int mat = 0;
    V3 bc; float br = 1; // bounding sphere
    float margin = 0.05f;
};

// A soft rectangular light seen in reflections ("softbox").
struct SoftBox {
    V3 dir, right, up;
    float w, h, round, soft;
    V3 col;
    float falloff = 0.f; // brighter centre
    SoftBox(V3 d, V3 upHint, float w_, float h_, V3 c, float soft_ = 0.02f, float round_ = 0.5f, float falloff_ = 0.3f)
        : w(w_), h(h_), round(round_), soft(soft_), col(c), falloff(falloff_) {
        dir = normalize(d);
        right = normalize(cross(upHint, dir));
        up = cross(dir, right);
    }
    V3 eval(V3 d, float blur) const {
        float c = dot(d, dir);
        if (c <= 0.05f) return V3(0);
        float x = dot(d, right) / c, y = dot(d, up) / c;
        float dist = sdRoundRect2(x, y, w, h, round * std::min(w, h));
        float s = soft + blur;
        float m = 1.f - smoothstep(-s, s, dist);
        if (m <= 0) return V3(0);
        float r = std::sqrt(sq(x / w) + sq(y / h));
        float fall = 1.f - falloff * saturate(r);
        // when blurred, spread the energy (keep the integral roughly constant)
        float area = (w + s) * (h + s), area0 = (w + soft) * (h + soft);
        return col * (m * fall * area0 / area);
    }
};

struct Scene {
    std::string name;
    // camera
    V3 camPos{0, 0, 10}, camTarget{0, 0, 0}, camUp{0, 1, 0};
    float fov = 35.f;       // vertical, degrees
    float aperture = 0.f;   // lens radius
    float focusDist = 0.f;  // 0 = distance to target
    float shiftX = 0, shiftY = 0;

    std::vector<Material> mats;
    std::vector<Obj> objs;
    std::vector<Light> lights;
    std::function<V3(V3, float)> env; // (direction, blur) -> radiance
    std::function<V3(V3)> ambientEnv;  // optional: light used for ambient (default env)

    // optional infinite backdrop plane
    bool backdrop = false;
    V3 bdPoint{0}, bdNormal{0, 0, 1}, bdU{1, 0, 0}, bdV{0, 1, 0};
    std::function<V3(V3)> bdAlbedo, bdEmit;
    float bdGloss = 0.f, bdRough = 0.05f;
    std::function<V3(V3, V3)> fog; // (radiance, hit point) -> radiance; optional

    float aoDist = 0.5f, aoStrength = 1.f, ambient = 1.f;

    // caustics on the backdrop
    long photons = 0;
    int causticRes = 1400;
    float causticBlur = 1.5f;    // cells
    float causticScale = 1.f;
    float causticRegion[4] = {0, 0, 0, 0}; // u0 u1 v0 v1; auto when all zero
    // volume glow
    int volRes = 0;
    float volBlur = 1.f, volScale = 1.f;

    // integrator
    int maxDepth = 6, splitDepth = 2, maxInternal = 6;
    float epsBase = 2e-4f, normalEps = 4e-4f, tMax = 200.f;

    // post
    float exposure = 1.f;
    int tonemap = 0; // 0 AgX, 1 ACES, 2 PBR neutral
    float bloom = 0.04f, bloomRadius = 0.006f, bloomThreshold = 1.f;
    float vignette = 0.2f;
    float saturation = 1.f, contrast = 1.f;
    float grain = 0.010f;
    std::function<V3(V3, float, float)> grade; // display-space colour, sx, sy in [0,1]

    // sampling
    int sppMin = 4, sppMax = 32;
    float adaptThresh = 0.004f;

    int addMat(const Material &m) { mats.push_back(m); return (int)mats.size() - 1; }
    void add(int mat, V3 c, float r, std::function<float(V3)> f, float margin = -1) {
        Obj o; o.f = std::move(f); o.mat = mat; o.bc = c; o.br = r;
        o.margin = margin >= 0 ? margin : 0.05f * r + 0.02f;
        objs.push_back(std::move(o));
    }
};

using SceneFn = std::function<void(Scene &)>;
void registerScenes(std::vector<std::pair<std::string, SceneFn>> &out);

} // namespace wr
