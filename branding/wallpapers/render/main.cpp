// wallrender: renders the Zirah 3D wallpapers.
//   wallrender list
//   wallrender <scene> -o out.png [-w 3840 -h 2400] [--spp MIN MAX] [--photons SCALE]
//              [--hdr save.pfm] [--from-hdr in.pfm] [--preview small.png] [--region X Y W H]
#include "renderer.h"
#include <QImage>
#include <QImageWriter>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace wr;

int main(int argc, char **argv) {
    std::vector<std::pair<std::string, SceneFn>> scenes;
    registerScenes(scenes);
    if (argc < 2 || !std::strcmp(argv[1], "list")) {
        for (auto &s : scenes) std::printf("%s\n", s.first.c_str());
        return argc < 2 ? 1 : 0;
    }
    if (!std::strcmp(argv[1], "sheet") && argc > 4) {
        // wallrender sheet OUT.png COLS IN... : tile images (each scaled to 480 wide) for review
        int cols = std::atoi(argv[3]), n = argc - 4, tw = 480, th = 300;
        int rows = (n + cols - 1) / cols;
        QImage sheet(cols * tw + (cols - 1) * 6, rows * th + (rows - 1) * 6, QImage::Format_RGB888);
        sheet.fill(Qt::black);
        for (int i = 0; i < n; ++i) {
            QImage im(argv[4 + i]);
            if (im.isNull()) continue;
            im = im.convertToFormat(QImage::Format_RGB888).scaled(tw, th, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
            int ox = (i % cols) * (tw + 6), oy = (i / cols) * (th + 6);
            for (int y = 0; y < th; ++y) std::memcpy(sheet.scanLine(oy + y) + ox * 3, im.constScanLine(y), tw * 3);
        }
        return sheet.save(argv[2]) ? 0 : 1;
    }
    if (!std::strcmp(argv[1], "crop") && argc == 8) {
        // wallrender crop IN OUT X Y W H : 1:1 crop for checking detail
        QImage im(argv[2]);
        return im.copy(std::atoi(argv[4]), std::atoi(argv[5]), std::atoi(argv[6]), std::atoi(argv[7])).save(argv[3]) ? 0 : 1;
    }
    std::string name = argv[1], out, hdrOut, hdrIn, preview;
    RenderOpts o;
    float ovExposure = -1, ovContrast = -1, ovSat = -1, ovBloom = -1;
    int ovTonemap = -1;
    for (int i = 2; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() { return i + 1 < argc ? std::string(argv[++i]) : std::string(); };
        if (a == "-o") out = next();
        else if (a == "-w") o.width = std::atoi(next().c_str());
        else if (a == "-h") o.height = std::atoi(next().c_str());
        else if (a == "--spp") { o.sppMin = std::atoi(next().c_str()); o.sppMax = std::atoi(next().c_str()); }
        else if (a == "--photons") o.photonScale = std::atof(next().c_str());
        else if (a == "--hdr") hdrOut = next();
        else if (a == "--from-hdr") hdrIn = next();
        else if (a == "--preview") preview = next();
        else if (a == "--threads") o.threads = std::atoi(next().c_str());
        else if (a == "--region") for (int k = 0; k < 4; ++k) o.region[k] = std::atoi(next().c_str());
        else if (a == "--exposure") ovExposure = std::atof(next().c_str());
        else if (a == "--tonemap") ovTonemap = std::atoi(next().c_str());
        else if (a == "--contrast") ovContrast = std::atof(next().c_str());
        else if (a == "--sat") ovSat = std::atof(next().c_str());
        else if (a == "--bloom") ovBloom = std::atof(next().c_str());
        else { std::fprintf(stderr, "unknown option %s\n", a.c_str()); return 1; }
    }
    Scene sc;
    bool found = false;
    for (auto &s : scenes)
        if (s.first == name) { s.second(sc); found = true; }
    if (!found) { std::fprintf(stderr, "no scene %s\n", name.c_str()); return 1; }
    sc.name = name;
    if (ovExposure >= 0) sc.exposure = ovExposure;
    if (ovTonemap >= 0) sc.tonemap = ovTonemap;
    if (ovContrast >= 0) sc.contrast = ovContrast;
    if (ovSat >= 0) sc.saturation = ovSat;
    if (ovBloom >= 0) sc.bloom = ovBloom;
    // Caustic grid and photon count follow the output size (the scene values are for 3840 wide).
    float rs = std::sqrt(o.width / 3840.f);
    o.causticResScale = std::min(1.f, rs * 1.15f);

    auto t0 = std::chrono::steady_clock::now();
    Image img;
    if (!hdrIn.empty()) {
        if (!readPFM(hdrIn, img)) { std::fprintf(stderr, "cannot read %s\n", hdrIn.c_str()); return 1; }
        o.width = img.w; o.height = img.h;
    } else {
        std::fprintf(stderr, "%s %dx%d\n", name.c_str(), o.width, o.height);
        Renderer r(sc, o);
        r.prepare();
        img = r.render();
        if (!hdrOut.empty()) writePFM(hdrOut, img);
    }
    int fw = o.region[2] > 0 ? o.width : img.w, fh = o.region[2] > 0 ? o.height : img.h;
    auto rgb = Renderer::post(sc, img, fw, fh, o.region[2] > 0 ? o.region[0] : 0, o.region[2] > 0 ? o.region[1] : 0);
    QImage q(img.w, img.h, QImage::Format_RGB888);
    for (int y = 0; y < img.h; ++y) std::memcpy(q.scanLine(y), &rgb[(size_t)y * img.w * 3], (size_t)img.w * 3);
    // JPEG at quality 92 (the image build turns it into WebP); PNG otherwise
    bool jpg = out.size() > 4 && (out.substr(out.size() - 4) == ".jpg" || out.substr(out.size() - 5) == ".jpeg");
    QImageWriter wr(QString::fromStdString(out), jpg ? "jpg" : "png");
    if (jpg) { wr.setQuality(92); wr.setOptimizedWrite(true); wr.setProgressiveScanWrite(true); }
    if (!out.empty() && !wr.write(q)) { std::fprintf(stderr, "cannot write %s\n", out.c_str()); return 1; }
    if (!preview.empty()) q.scaled(960, 600, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).save(QString::fromStdString(preview));
    double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::fprintf(stderr, "%s done in %.1fs\n", name.c_str(), secs);
    return 0;
}
