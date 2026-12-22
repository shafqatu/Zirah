// styler: gives any picture the look of the three classic Zirah themes.
//
//   styler INPUT OUTDIR NAME [--preview DIR] [--only unix|gray|mono]
//
// writes OUTDIR/unix-NAME.png, OUTDIR/gray-NAME.png and OUTDIR/mono-NAME.png
// at 3840x2400 (the input is cropped to 16:10). Each look is made at
// 1920x1200 and doubled with nearest-neighbour scaling, so one "classic"
// pixel is two screen pixels, like the old desktops at 2x scaling.
//   unix: posterised to 12 muted CDE-like slate/teal colours, granite grain
//         at the colour edges and a faint crosshatch (8-bit paletted PNG)
//   gray: 8x8 Bayer ordered dither to the 216-colour web-safe cube (8-bit paletted PNG)
//   mono: black and white, Atkinson dither (1-bit PNG)
// Input: anything QImage reads (PNG, JPEG, ...) and WebP through the system libwebp.
#include <QImage>
#include <QList>
#include <QString>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#ifdef HAVE_WEBP
extern "C" {
uint8_t *WebPDecodeRGBA(const uint8_t *data, size_t data_size, int *width, int *height);
void WebPFree(void *ptr);
}
#endif

namespace {

// Unix and Mono: the share of the picture darker than white (0.99: the brightest
// 1% is white). Higher for a picture whose light is a glow around a small bright
// spot, as Dusk's sun, so the glow doesn't turn white with it.
float gWhite = 0.99f;

const int WW = 1920, WH = 1200;

struct Img {
    int w = 0, h = 0;
    std::vector<float> px; // sRGB-encoded RGB in [0,1]
    float *at(int x, int y) { return &px[((size_t)y * w + x) * 3]; }
};

uint32_t hash(uint32_t v) {
    uint32_t s = v * 747796405u + 2891336453u;
    uint32_t w = ((s >> ((s >> 28u) + 4u)) ^ s) * 277803737u;
    return (w >> 22u) ^ w;
}
float hashF(uint32_t v) { return (hash(v) >> 8) * (1.f / 16777216.f); }

QImage load(const std::string &path) {
    QImage im(QString::fromStdString(path));
#ifdef HAVE_WEBP
    if (im.isNull()) {
        FILE *f = std::fopen(path.c_str(), "rb");
        if (f) {
            std::vector<uint8_t> buf;
            uint8_t tmp[65536];
            size_t n;
            while ((n = std::fread(tmp, 1, sizeof tmp, f)) > 0) buf.insert(buf.end(), tmp, tmp + n);
            std::fclose(f);
            int w = 0, h = 0;
            uint8_t *rgba = WebPDecodeRGBA(buf.data(), buf.size(), &w, &h);
            if (rgba) {
                im = QImage(rgba, w, h, w * 4, QImage::Format_RGBA8888).copy();
                WebPFree(rgba);
            }
        }
    }
#endif
    return im;
}

// crop to 16:10 around the centre and scale to the working size
Img prepare(const QImage &src) {
    QImage im = src.convertToFormat(QImage::Format_RGB888);
    double ar = 16.0 / 10.0;
    int cw = im.width(), ch = im.height();
    if (cw > ch * ar) cw = int(ch * ar + 0.5); else ch = int(cw / ar + 0.5);
    im = im.copy((im.width() - cw) / 2, (im.height() - ch) / 2, cw, ch)
             .scaled(WW, WH, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    Img o;
    o.w = WW; o.h = WH;
    o.px.resize((size_t)WW * WH * 3);
    for (int y = 0; y < WH; ++y) {
        const uint8_t *row = im.constScanLine(y);
        for (int x = 0; x < WW * 3; ++x) o.px[(size_t)y * WW * 3 + x] = row[x] / 255.f;
    }
    return o;
}

float toLin(float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); }

void toLab(const float *rgb, float &L, float &a, float &b) {
    float r = toLin(rgb[0]), g = toLin(rgb[1]), bl = toLin(rgb[2]);
    float X = (0.4124f * r + 0.3576f * g + 0.1805f * bl) / 0.95047f;
    float Y = 0.2126f * r + 0.7152f * g + 0.0722f * bl;
    float Z = (0.0193f * r + 0.1192f * g + 0.9505f * bl) / 1.08883f;
    auto f = [](float t) { return t > 0.008856f ? std::cbrt(t) : 7.787f * t + 16.f / 116.f; };
    float fx = f(X), fy = f(Y), fz = f(Z);
    L = 116 * fy - 16; a = 500 * (fx - fy); b = 200 * (fy - fz);
}

// Writes a 2x nearest-neighbour copy (1920x1200 -> 3840x2400) as a paletted
// PNG: 1-bit when only black and white are used, else 8-bit indexed.
bool writeOut(const std::vector<uint8_t> &rgb, const std::string &dir, const std::string &file, const std::string &preview) {
    std::vector<QRgb> table;
    std::vector<uint8_t> idx((size_t)WW * WH);
    for (size_t i = 0; i < idx.size(); ++i) {
        QRgb c = qRgb(rgb[i * 3], rgb[i * 3 + 1], rgb[i * 3 + 2]);
        size_t k = 0;
        while (k < table.size() && table[k] != c) ++k;
        if (k == table.size()) {
            if (table.size() == 256) { std::fprintf(stderr, "%s: more than 256 colours\n", file.c_str()); return false; }
            table.push_back(c);
        }
        idx[i] = (uint8_t)k;
    }
    bool mono = table.size() <= 2;
    QImage big(WW * 2, WH * 2, mono ? QImage::Format_Mono : QImage::Format_Indexed8);
    if (mono) {
        // fixed order: 0 = black, 1 = white
        std::vector<uint8_t> remap(table.size());
        for (size_t k = 0; k < table.size(); ++k) remap[k] = qRed(table[k]) > 127 ? 1 : 0;
        big.setColorTable({qRgb(0, 0, 0), qRgb(255, 255, 255)});
        for (int y = 0; y < WH * 2; ++y)
            for (int x = 0; x < WW * 2; ++x) big.setPixel(x, y, remap[idx[(size_t)(y / 2) * WW + x / 2]]);
    } else {
        big.setColorTable(QList<QRgb>(table.begin(), table.end()));
        for (int y = 0; y < WH * 2; ++y) {
            uint8_t *row = big.scanLine(y);
            const uint8_t *src = &idx[(size_t)(y / 2) * WW];
            for (int x = 0; x < WW * 2; ++x) row[x] = src[x / 2];
        }
    }
    if (!preview.empty())
        big.convertToFormat(QImage::Format_RGB888)
            .scaled(960, 600, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
            .save(QString::fromStdString(preview + "/" + file + ".png"));
    return big.save(QString::fromStdString(dir + "/" + file + ".png"), "PNG", 0); // 0 = smallest file
}

// ---------------------------------------------------------------- unix
std::vector<uint8_t> styleUnix(Img im) {
    static const uint32_t pal[12] = {0x1B2433, 0x2C3A50, 0x45577A, 0x667A9C, 0x8E9FBB, 0xBAC5D6,
                                     0x1C2F31, 0x2B4A4D, 0x41696B, 0x628D8E, 0x8DB0AE, 0xBDD3CF};
    float pl[12][3];
    for (int i = 0; i < 12; ++i) {
        float c[3] = {((pal[i] >> 16) & 255) / 255.f, ((pal[i] >> 8) & 255) / 255.f, (pal[i] & 255) / 255.f};
        toLab(c, pl[i][0], pl[i][1], pl[i][2]);
    }
    // the palette spans L ~14..82: map the picture's own range onto it
    std::vector<float> Ls((size_t)im.w * im.h);
    for (size_t i = 0; i < Ls.size(); ++i) { float a, b; toLab(&im.px[i * 3], Ls[i], a, b); }
    std::vector<float> sorted = Ls;
    std::nth_element(sorted.begin(), sorted.begin() + sorted.size() / 100, sorted.end());
    float lo = sorted[sorted.size() / 100];
    const size_t top = std::min(sorted.size() - 1, (size_t)(sorted.size() * gWhite));
    std::nth_element(sorted.begin(), sorted.begin() + top, sorted.end());
    float hi = sorted[top];
    std::vector<uint8_t> out((size_t)im.w * im.h * 3);
    for (int y = 0; y < im.h; ++y)
        for (int x = 0; x < im.w; ++x) {
            size_t i = (size_t)y * im.w + x;
            float L, a, b;
            toLab(&im.px[i * 3], L, a, b);
            L = 16 + 64 * std::clamp((L - lo) / std::max(hi - lo, 1.f), 0.f, 1.f);
            // greens and sea-greens go to the teal ramp, everything else (greys,
            // blues, warm colours) to the slate ramp. Sky cyan has a strongly
            // negative b; letting it in turned the bottom of a blue sky green.
            int fam = (a < -6.f && b > -15.f && a < -0.25f * std::fabs(b) - 2.f) ? 6 : 0;
            // granite: grain that only shows where two colours meet
            L += (hashF((uint32_t)i * 2654435761u) + hashF((uint32_t)i * 2246822519u) - 1.f) * 5.f;
            int best = fam;
            float bd = 1e9f;
            for (int k = fam; k < fam + 6; ++k) {
                float d = std::fabs(L - pl[k][0]);
                if (d < bd) { bd = d; best = k; }
            }
            // faint crosshatch, like a CDE backdrop bitmap
            bool hatch = ((x + y) % 4 == 0) || ((x - y + 4096) % 4 == 0);
            float m = hatch ? 0.93f : 1.f;
            uint32_t c = pal[best];
            out[i * 3] = (uint8_t)(((c >> 16) & 255) * m + 0.5f);
            out[i * 3 + 1] = (uint8_t)(((c >> 8) & 255) * m + 0.5f);
            out[i * 3 + 2] = (uint8_t)((c & 255) * m + 0.5f);
        }
    return out;
}

// ---------------------------------------------------------------- gray
std::vector<uint8_t> styleGray(Img im) {
    static const int bayer[8][8] = {{0, 32, 8, 40, 2, 34, 10, 42}, {48, 16, 56, 24, 50, 18, 58, 26},
                                    {12, 44, 4, 36, 14, 46, 6, 38}, {60, 28, 52, 20, 62, 30, 54, 22},
                                    {3, 35, 11, 43, 1, 33, 9, 41}, {51, 19, 59, 27, 49, 17, 57, 25},
                                    {15, 47, 7, 39, 13, 45, 5, 37}, {63, 31, 55, 23, 61, 29, 53, 21}};
    std::vector<uint8_t> out((size_t)im.w * im.h * 3);
    for (int y = 0; y < im.h; ++y)
        for (int x = 0; x < im.w; ++x) {
            float t = (bayer[y & 7][x & 7] + 0.5f) / 64.f - 0.5f;
            float *p = im.at(x, y);
            for (int k = 0; k < 3; ++k) {
                int lv = (int)std::floor(std::clamp(p[k], 0.f, 1.f) * 5.f + t + 0.5f);
                out[((size_t)y * im.w + x) * 3 + k] = (uint8_t)(std::clamp(lv, 0, 5) * 51);
            }
        }
    return out;
}

// ---------------------------------------------------------------- mono
std::vector<uint8_t> styleMono(Img im) {
    int n = im.w * im.h;
    std::vector<float> g(n);
    for (int i = 0; i < n; ++i) g[i] = 0.299f * im.px[i * 3] + 0.587f * im.px[i * 3 + 1] + 0.114f * im.px[i * 3 + 2];
    // unsharp mask so the shapes stay crisp
    std::vector<float> bl = g, tmp(n);
    for (int pass = 0; pass < 3; ++pass) {
        const int r = 2;
        for (int y = 0; y < im.h; ++y)
            for (int x = 0; x < im.w; ++x) {
                float s = 0;
                for (int k = -r; k <= r; ++k) s += bl[y * im.w + std::clamp(x + k, 0, im.w - 1)];
                tmp[y * im.w + x] = s / (2 * r + 1);
            }
        for (int y = 0; y < im.h; ++y)
            for (int x = 0; x < im.w; ++x) {
                float s = 0;
                for (int k = -r; k <= r; ++k) s += tmp[std::clamp(y + k, 0, im.h - 1) * im.w + x];
                bl[y * im.w + x] = s / (2 * r + 1);
            }
    }
    for (int i = 0; i < n; ++i) g[i] = g[i] + 0.8f * (g[i] - bl[i]);
    // levels: 1% / 99% (--white) to black / white, then an S-curve
    std::vector<float> s = g;
    std::nth_element(s.begin(), s.begin() + n / 100, s.end());
    float lo = s[n / 100];
    const int top = std::min(n - 1, (int)(n * gWhite));
    std::nth_element(s.begin(), s.begin() + top, s.end());
    float hi = s[top];
    for (int i = 0; i < n; ++i) {
        float v = std::clamp((g[i] - lo) / std::max(hi - lo, 1e-3f), 0.f, 1.f);
        float a = std::pow(v, 1.35f), b = std::pow(1 - v, 1.35f);
        g[i] = a / (a + b);
    }
    // Atkinson: 6/8 of the error to six neighbours
    std::vector<uint8_t> out((size_t)n * 3);
    for (int y = 0; y < im.h; ++y)
        for (int x = 0; x < im.w; ++x) {
            float v = g[y * im.w + x];
            float q = v >= 0.5f ? 1.f : 0.f;
            float e = (v - q) / 8.f;
            auto add = [&](int xx, int yy) { if (xx >= 0 && xx < im.w && yy < im.h) g[yy * im.w + xx] += e; };
            add(x + 1, y); add(x + 2, y); add(x - 1, y + 1); add(x, y + 1); add(x + 1, y + 1); add(x, y + 2);
            uint8_t c = q > 0 ? 255 : 0;
            out[((size_t)y * im.w + x) * 3] = out[((size_t)y * im.w + x) * 3 + 1] = out[((size_t)y * im.w + x) * 3 + 2] = c;
        }
    return out;
}

} // namespace

int main(int argc, char **argv) {
    if (argc < 4) {
        std::fprintf(stderr, "usage: styler INPUT OUTDIR NAME [--preview DIR] [--only unix|gray|mono] [--white FRACTION]\n");
        return 1;
    }
    std::string in = argv[1], dir = argv[2], name = argv[3], preview, only;
    for (int i = 4; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--preview" && i + 1 < argc) preview = argv[++i];
        else if (a == "--only" && i + 1 < argc) only = argv[++i];
        else if (a == "--white" && i + 1 < argc) gWhite = std::clamp(std::strtof(argv[++i], nullptr), 0.5f, 1.f);
    }
    QImage src = load(in);
    if (src.isNull()) { std::fprintf(stderr, "cannot read %s\n", in.c_str()); return 1; }
    Img im = prepare(src);
    bool ok = true;
    if (only.empty() || only == "unix") ok = writeOut(styleUnix(im), dir, "unix-" + name, preview) && ok;
    if (only.empty() || only == "gray") ok = writeOut(styleGray(im), dir, "gray-" + name, preview) && ok;
    if (only.empty() || only == "mono") ok = writeOut(styleMono(im), dir, "mono-" + name, preview) && ok;
    if (!ok) { std::fprintf(stderr, "writing failed\n"); return 1; }
    return 0;
}
