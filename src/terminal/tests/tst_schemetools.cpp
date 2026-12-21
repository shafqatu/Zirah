// SPDX-License-Identifier: GPL-3.0-or-later
// Zirah Terminal's colour files, colours from a picture and background
// pictures (schemetools.h). Every colour here is made up.
#include "../schemetools.h"

#include <QColor>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QPainter>
#include <QRegularExpression>
#include <QSet>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QUrl>
#include <QGuiApplication>
#include <QtTest>

#include <cmath>

#ifndef ZIRAH_SCHEME_SAMPLES
#define ZIRAH_SCHEME_SAMPLES ""
#endif

namespace
{
QVariantMap madeUp()
{
    // All different, so nothing can pass by landing in the wrong place
    return {{"name", "Harbour Lights"},
            {"kind", "dark"},
            {"bg", "#101820"},
            {"fg", "#D8E0E8"},
            {"cursor", "#F2A03D"},
            {"selection", "#2E4054"},
            {"selectionText", ""},
            {"palette", QVariantList{"#1C2630", "#E0605A", "#6CC27E", "#D9B44A", "#5E9BE6", "#B987E0", "#4FC4C2", "#B8C2CC",
                                     "#4A5868", "#F08A84", "#94DDA4", "#EBCB74", "#8BB8F2", "#D2A9EF", "#7EDBD9", "#F0F4F8"}}};
}

// base16 has no room for all of a scheme: its ANSI 0 is the page, 7 the
// text, the bright colours repeat the normal ones and the cursor is the text
QVariantMap fitsBase16(QVariantMap s)
{
    QVariantList p = s["palette"].toList();
    p[0] = s["bg"];
    p[7] = s["fg"];
    for (int i = 1; i <= 6; ++i) p[i + 8] = p[i];
    s["palette"] = p;
    s["cursor"] = s["fg"];
    return s;
}

double hueOf(const QColor &c) { return c.toHsl().hslHueF() * 360.0; }
double hueGap(double a, double b) { return std::fabs(std::fmod(a - b + 540.0, 360.0) - 180.0); }
} // namespace

class SchemeToolsTest : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    QTemporaryDir m_runtime;
    SchemeTools *m_tools = nullptr;

    QString sampleDir() const
    {
        const QString given = QStringLiteral(ZIRAH_SCHEME_SAMPLES);
        return given.isEmpty() ? QFINDTESTDATA("samples") : given;
    }
    QString extOf(const QString &format) const
    {
        for (const QVariant &f : m_tools->formats())
            if (f.toMap()["id"] == format) return f.toMap()["ext"].toString();
        return {};
    }
    QString picture(const QString &name, const QImage &image)
    {
        const QString path = m_dir.filePath(name);
        image.save(path);
        return path;
    }
    QImage filled(int w, int h, const QColor &c)
    {
        QImage image(w, h, QImage::Format_RGB32);
        image.fill(c);
        return image;
    }
    // prepare() and its answer; `why` gets failed()'s sentence
    QVariantMap prepared(const QVariantMap &request, QString *why = nullptr, QString *idOut = nullptr)
    {
        QVariantMap got;
        bool done = false;
        const QString id = m_tools->prepare(request);
        if (idOut) *idOut = id;
        const auto a = connect(m_tools, &SchemeTools::prepared, this, [&](const QString &i, const QVariantMap &r) {
            if (i == id) got = r, done = true;
        });
        const auto b = connect(m_tools, &SchemeTools::failed, this, [&](const QString &i, const QString &w) {
            if (i == id) {
                if (why) *why = w;
                done = true;
            }
        });
        if (!QTest::qWaitFor([&] { return done; }, 60000) && why) *why = QStringLiteral("no answer within a minute");
        disconnect(a);
        disconnect(b);
        return got;
    }
    QImage resultImage(const QVariantMap &result) { return QImage(QUrl(result["file"].toString()).toLocalFile()); }
    double lowestOver(const QImage &image, const QColor &text)
    {
        double lowest = 21;
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x) lowest = std::min(lowest, m_tools->contrast(text, QColor(image.pixel(x, y))));
        return lowest;
    }

  private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        QVERIFY(m_runtime.isValid());
        qputenv("XDG_RUNTIME_DIR", QFile::encodeName(m_runtime.path()));
        QVERIFY2(QDir(sampleDir()).exists(), qPrintable(sampleDir()));
        m_tools = new SchemeTools(this);
    }

    void formatsListed()
    {
        QStringList ids;
        for (const QVariant &f : m_tools->formats()) {
            const QVariantMap m = f.toMap();
            QVERIFY(!m["name"].toString().isEmpty());
            QVERIFY(m.contains("ext"));
            ids << m["id"].toString();
        }
        QCOMPARE(ids, (QStringList{"iterm2", "ghostty", "windows-terminal", "kitty", "alacritty", "wezterm", "xresources", "base16"}));
    }

    void roundTrip_data()
    {
        QTest::addColumn<QString>("format");
        for (const QVariant &f : m_tools->formats()) {
            const QString id = f.toMap()["id"].toString();
            QTest::newRow(qPrintable(id)) << id;
        }
    }
    void roundTrip()
    {
        QFETCH(QString, format);
        const QVariantMap scheme = format == "base16" ? fitsBase16(madeUp()) : madeUp();
        const QString path = m_dir.filePath("Round trip " + format + extOf(format));
        QCOMPARE(m_tools->writeFile(scheme, format, path), QString());
        const QVariantMap read = m_tools->readFile(path);
        QVERIFY2(read["ok"].toBool(), qPrintable(read["error"].toString()));
        QCOMPARE(read["format"].toString(), format);
        const QVariantMap back = read["scheme"].toMap();
        for (const char *key : {"bg", "fg", "cursor", "selection"}) QCOMPARE(back[key].toString(), scheme[key].toString());
        QCOMPARE(back["palette"].toStringList(), scheme["palette"].toStringList());
        QCOMPARE(back["kind"].toString(), QStringLiteral("dark"));
        QCOMPARE(back["selectionText"].toString(), QString());
        // Formats with a name keep it; the others take the file's
        const bool named = format == "windows-terminal" || format == "kitty" || format == "wezterm" || format == "base16";
        QCOMPARE(back["name"].toString(), named ? QStringLiteral("Harbour Lights") : "Round trip " + format);
    }

    // A colour with alpha (as Looks.js has) is saved as it looks over the page
    void seeThroughSelection()
    {
        QVariantMap scheme = madeUp();
        scheme["selection"] = "#80FFFFFF";
        const QString path = m_dir.filePath("see-through.conf");
        QCOMPARE(m_tools->writeFile(scheme, "kitty", path), QString());
        QCOMPARE(m_tools->readFile(path)["scheme"].toMap()["selection"].toString(), QStringLiteral("#888C90"));
    }

    void samples_data()
    {
        QTest::addColumn<QString>("file");
        QTest::addColumn<QString>("format");
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("kind");
        QTest::addColumn<QString>("bg");
        QTest::addColumn<QString>("red");
        QTest::addColumn<QString>("brightWhite");
        QTest::addColumn<QString>("selection");
        QTest::newRow("iTerm2") << "harbour.itermcolors" << "iterm2" << "harbour" << "dark" << "#12202C" << "#E06C64" << "#F4F8FC" << "#2C4258";
        QTest::newRow("Ghostty") << "driftwood" << "ghostty" << "driftwood" << "dark" << "#2A2420" << "#D4685A" << "#F8EEE0" << "#4A3E34";
        QTest::newRow("Windows Terminal") << "lagoon.json" << "windows-terminal" << "Lagoon" << "dark" << "#0B2230" << "#EF6F6C" << "#EEF8FB" << "#1F4A60";
        QTest::newRow("settings.json") << "wt-settings.json" << "windows-terminal" << "Copper Night" << "dark" << "#1E1612" << "#E2725B" << "#FFF4EA" << "#4A3528";
        QTest::newRow("kitty") << "orchard.conf" << "kitty" << "Orchard" << "light" << "#F6F1E7" << "#B23A2E" << "" << "#C5C1B8";
        QTest::newRow("Alacritty") << "slate.toml" << "alacritty" << "slate" << "dark" << "#1B1F24" << "#E0675F" << "#F6F8FA" << "#3A4350";
        QTest::newRow("Alacritty YAML") << "slate-old.yml" << "alacritty" << "slate-old" << "dark" << "#1B1F24" << "#E0675F" << "#F6F8FA" << "#3A4350";
        QTest::newRow("WezTerm") << "dusk.toml" << "wezterm" << "Dusk" << "dark" << "#1A1424" << "#E46A78" << "#F6F2FC" << "#3C3052";
        QTest::newRow("Xresources") << "meadow.Xresources" << "xresources" << "meadow" << "dark" << "#18221A" << "#E06A5E" << "#F2F8F0" << "#304434";
        QTest::newRow("base16") << "pebble.yaml" << "base16" << "Pebble" << "dark" << "#1E2124" << "#E06C6C" << "#F4F6F8" << "#363C42";
        QTest::newRow("base16 palette") << "pebble-tinted.yaml" << "base16" << "Pebble Tinted" << "dark" << "#1E2124" << "#E06C6C" << "#F4F6F8" << "#363C42";
    }
    void samples()
    {
        QFETCH(QString, file);
        QFETCH(QString, format);
        QFETCH(QString, name);
        QFETCH(QString, kind);
        QFETCH(QString, bg);
        QFETCH(QString, red);
        QFETCH(QString, brightWhite);
        QFETCH(QString, selection);
        const QVariantMap read = m_tools->readFile(sampleDir() + "/" + file);
        QVERIFY2(read["ok"].toBool(), qPrintable(read["error"].toString()));
        QCOMPARE(read["format"].toString(), format);
        const QVariantMap s = read["scheme"].toMap();
        QCOMPARE(s["name"].toString(), name);
        QCOMPARE(s["kind"].toString(), kind);
        QCOMPARE(s["bg"].toString(), bg);
        QCOMPARE(s["selection"].toString(), selection);
        const QStringList palette = s["palette"].toStringList();
        QCOMPARE(palette.size(), 16);
        static const QRegularExpression hex("^#[0-9A-F]{6}$");
        for (const QString &c : palette) QVERIFY2(hex.match(c).hasMatch(), qPrintable(c));
        QCOMPARE(palette[1], red);
        if (!brightWhite.isEmpty()) QCOMPARE(palette[15], brightWhite);
    }

    void samplesAgree()
    {
        // The same colours in Alacritty's two ways, and base16's two layouts
        const auto scheme = [&](const char *f) {
            QVariantMap s = m_tools->readFile(sampleDir() + "/" + f)["scheme"].toMap();
            s.remove("name");
            return s;
        };
        QCOMPARE(scheme("slate.toml"), scheme("slate-old.yml"));
        QCOMPARE(scheme("pebble.yaml"), scheme("pebble-tinted.yaml"));
        // base16's slots on the ANSI colours, as base16-shell has them
        const QStringList p = scheme("pebble.yaml")["palette"].toStringList();
        QCOMPARE(p, (QStringList{"#1E2124", "#E06C6C", "#88C47C", "#E0C068", "#6CA4E0", "#B48CE0", "#68C4C0", "#C8CED4",
                                 "#5C646C", "#E06C6C", "#88C47C", "#E0C068", "#6CA4E0", "#B48CE0", "#68C4C0", "#F4F6F8"}));
        // iTerm2's integers, Xresources' #define and rgb:, Ghostty's colour without #
        QCOMPARE(scheme("harbour.itermcolors")["palette"].toStringList().first(), QStringLiteral("#000000"));
        QCOMPARE(scheme("meadow.Xresources")["fg"].toString(), QStringLiteral("#DCE6D8"));
        QCOMPARE(scheme("meadow.Xresources")["cursor"].toString(), QStringLiteral("#F0C860"));
        QCOMPARE(scheme("wt-settings.json")["palette"].toStringList()[5], QStringLiteral("#C58DB8"));
    }

    void foundByContent()
    {
        // The name says nothing, or the wrong thing: what's inside counts
        const auto copy = [&](const char *from, const char *to) {
            const QString target = m_dir.filePath(to);
            QFile::remove(target);
            QVERIFY(QFile::copy(sampleDir() + "/" + from, target));
        };
        copy("orchard.conf", "colours.txt");
        copy("lagoon.json", "lagoon.conf");
        copy("dusk.toml", "dusk.yaml");
        copy("meadow.Xresources", "meadow");
        QCOMPARE(m_tools->readFile(m_dir.filePath("colours.txt"))["format"].toString(), QStringLiteral("kitty"));
        QCOMPARE(m_tools->readFile(m_dir.filePath("lagoon.conf"))["format"].toString(), QStringLiteral("windows-terminal"));
        QCOMPARE(m_tools->readFile(m_dir.filePath("dusk.yaml"))["format"].toString(), QStringLiteral("wezterm"));
        QCOMPARE(m_tools->readFile(m_dir.filePath("meadow"))["format"].toString(), QStringLiteral("xresources"));
        // A file: URL, as QML's file dialogs give
        QCOMPARE(m_tools->readFile(QUrl::fromLocalFile(m_dir.filePath("meadow")).toString())["format"].toString(), QStringLiteral("xresources"));
    }

    void missingColoursFilledIn()
    {
        // Orchard has the first eight colours only, no cursor, no selection
        const QVariantMap s = m_tools->readFile(sampleDir() + "/orchard.conf")["scheme"].toMap();
        const QStringList p = s["palette"].toStringList();
        for (int i = 0; i < 8; ++i) {
            const QColor normal(p[i]), bright(p[i + 8]);
            QVERIFY2(bright.toHsl().lightnessF() > normal.toHsl().lightnessF(), qPrintable(p[i] + " → " + p[i + 8]));
        }
        QCOMPARE(s["cursor"].toString(), s["fg"].toString());
        QCOMPARE(s["selection"].toString(), QStringLiteral("#C5C1B8"));   // a quarter of the way from page to text
    }

    void namesCleaned()
    {
        const QString path = m_dir.filePath("noisy.json");
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("{ \"name\": \"Bad\\u0007Name\\twith a very long tail that goes past forty characters\\u202e\", "
                "\"background\": \"#000000\", \"foreground\": \"#FFFFFF\" }");
        f.close();
        const QString name = m_tools->readFile(path)["scheme"].toMap()["name"].toString();
        QVERIFY(name.startsWith("BadName with a very long"));
        QVERIFY(name.size() <= 40);
        for (const QChar ch : name) QVERIFY(ch.unicode() >= 0x20 && ch.unicode() != 0x202E);
    }

    void refusals()
    {
        QVERIFY(!m_tools->readFile(m_dir.filePath("not there"))["ok"].toBool());
        QVERIFY(!m_tools->readFile(m_dir.path())["ok"].toBool());
        // Over 1 MB
        const QString big = m_dir.filePath("big.conf");
        QFile f(big);
        QVERIFY(f.open(QIODevice::WriteOnly));
        const QByteArray line("color1 #ff0000\n");
        for (int i = 0; i < 1024 * 1024 / line.size() + 10; ++i) f.write(line);
        f.close();
        const QVariantMap tooBig = m_tools->readFile(big);
        QVERIFY(!tooBig["ok"].toBool());
        QVERIFY(tooBig["error"].toString().contains("1 MB"));
        // Nothing it knows
        const QString junk = m_dir.filePath("junk.conf");
        QFile j(junk);
        QVERIFY(j.open(QIODevice::WriteOnly));
        j.write("Just some words.\nNo colours here at all.\n");
        j.close();
        const QVariantMap none = m_tools->readFile(junk);
        QVERIFY(!none["ok"].toBool());
        QVERIFY(!none["error"].toString().isEmpty());
        // Writing: a format it doesn't know, a scheme short of colours
        QVERIFY(!m_tools->writeFile(madeUp(), "nonsense", m_dir.filePath("x")).isEmpty());
        QVariantMap short3 = madeUp();
        short3["palette"] = QVariantList{"#000000", "#111111", "#222222"};
        QVERIFY(!m_tools->writeFile(short3, "kitty", m_dir.filePath("x")).isEmpty());
        QVERIFY(!m_tools->writeFile(madeUp(), "kitty", m_dir.filePath("no such folder/x.conf")).isEmpty());
    }

    void contrastValues()
    {
        QCOMPARE(m_tools->contrast(Qt::black, Qt::white), 21.0);
        QCOMPARE(m_tools->contrast(Qt::white, Qt::black), 21.0);
        QVERIFY(qAbs(m_tools->contrast(QColor("#777777"), Qt::white) - 4.48) < 0.005);
        QCOMPARE(m_tools->contrast(QColor("#3355AA"), QColor("#3355AA")), 1.0);
    }

    void fix_data()
    {
        QTest::addColumn<QString>("colour");
        QTest::addColumn<QString>("bg");
        QTest::newRow("blue on near black") << "#3355AA" << "#101010";
        QTest::newRow("dark slate on navy") << "#203040" << "#0E1621";
        QTest::newRow("yellow on white") << "#FFCC00" << "#FFFFFF";
        QTest::newRow("coral on paper") << "#F08070" << "#F6F1E7";
        QTest::newRow("grey on white") << "#777777" << "#FFFFFF";
        QTest::newRow("green on dark green") << "#2E7D32" << "#0C1A0E";
    }
    void fix()
    {
        QFETCH(QString, colour);
        QFETCH(QString, bg);
        const QColor before(colour), page(bg), after = m_tools->fix(before, page);
        QVERIFY2(m_tools->contrast(after, page) >= 4.5, qPrintable(after.name()));
        // The same hue; only the lightness moved, and the right way
        if (before.toHsl().hslSaturationF() > 0.05) QVERIFY2(hueGap(hueOf(before), hueOf(after)) <= 2.5, qPrintable(after.name()));
        const bool lighter = after.toHsl().lightnessF() > before.toHsl().lightnessF();
        QCOMPARE(lighter, QColor(page).toHsl().lightnessF() < 0.5);
    }
    void fixLeavesAlone()
    {
        QCOMPARE(m_tools->fix(QColor("#FFFFFF"), QColor("#000000")), QColor("#FFFFFF"));
        QCOMPARE(m_tools->fix(QColor("#1F5FAD"), QColor("#FBF8F1")), QColor("#1F5FAD"));
        // Out of reach: as far as it goes (black on a mid grey reaches 4.7, not 7)
        QCOMPARE(m_tools->fix(QColor("#808080"), QColor("#777777"), 7), QColor("#000000"));
    }

    void fromPicture()
    {
        // Greens into blues, light at the top, deep at the bottom
        QImage image(300, 200, QImage::Format_RGB32);
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x) {
                const double t = x / 299.0, l = 0.25 + 0.5 * (1 - y / 199.0);
                image.setPixelColor(x, y, QColor::fromHslF(float((125 + t * 90) / 360.0), 0.55f, float(l)));
            }
        const QString path = picture("greens and blues.png", image);
        for (const bool dark : {true, false}) {
            const QVariantMap s = m_tools->fromPicture(path, dark);
            QVERIFY2(!s.contains("error"), qPrintable(s["error"].toString()));
            QCOMPARE(s["name"].toString(), QStringLiteral("From the wallpaper"));
            QCOMPARE(s["kind"].toString(), dark ? QStringLiteral("dark") : QStringLiteral("light"));
            const QColor bg(s["bg"].toString());
            QVERIFY(m_tools->contrast(QColor(s["fg"].toString()), bg) >= 7);
            QVERIFY(m_tools->contrast(QColor(s["cursor"].toString()), bg) >= 4.5);
            QVERIFY(m_tools->contrast(QColor(s["fg"].toString()), QColor(s["selection"].toString())) >= 4.5);
            const QStringList p = s["palette"].toStringList();
            QCOMPARE(p.size(), 16);
            for (int i = 0; i < 16; ++i) {
                QVERIFY(QColor(p[i]).isValid());
                if (i == 0 || i == 8) continue;
                QVERIFY2(m_tools->contrast(QColor(p[i]), bg) >= (i == 7 || i == 15 ? 7 : 4.5),
                         qPrintable(QString("%1: %2 on %3").arg(i).arg(p[i], bg.name())));
            }
            // Green and blue come from the picture: near its hues
            QVERIFY2(hueGap(hueOf(QColor(p[2])), 125) <= 35, qPrintable(p[2]));
            QVERIFY2(hueGap(hueOf(QColor(p[4])), 215) <= 35, qPrintable(p[4]));
            // The same picture gives the same colours
            QCOMPARE(m_tools->fromPicture(path, dark), s);
        }
        QVERIFY(m_tools->fromPicture(m_dir.filePath("none.png"), true).contains("error"));
    }

    void adaptiveFade()
    {
        const QString white = picture("white.png", filled(400, 300, Qt::white));
        QVariantMap request{{"path", white}, {"key", "adaptive"}, {"width", 320}, {"height", 200}, {"fit", "fill"}, {"page", "#101418"},
                            {"text", "#FFFFFF"}, {"fade", 0.2}, {"soften", 0}, {"mono", false}, {"adaptive", true}};
        QString why;
        const QVariantMap r = prepared(request, &why);
        QVERIFY2(!r.isEmpty(), qPrintable(why));
        QVERIFY(r["before"].toDouble() < 4.5);
        QVERIFY(r["minContrast"].toDouble() >= 4.5);
        const QVariantList curve = r["curve"].toList();
        QCOMPARE(curve.size(), 40);
        for (const QVariant &v : curve) QVERIFY(v.toDouble() >= 4.5);
        QCOMPARE(r["width"].toInt(), 320);
        QCOMPARE(r["height"].toInt(), 200);
        QVERIFY(r["file"].toString().startsWith("file:///"));
        const QImage made = resultImage(r);
        QCOMPARE(made.size(), QSize(320, 200));
        QVERIFY(lowestOver(made, Qt::white) >= 4.5);
        QVERIFY(QUrl(r["file"].toString()).toLocalFile().startsWith(m_runtime.path() + "/zirah-terminal/"));

        // Without the adaptive step, white faded a fifth stays too bright
        request["adaptive"] = false;
        const QVariantMap plain = prepared(request);
        QVERIFY(plain["minContrast"].toDouble() < 4.5);
        QCOMPARE(plain["minContrast"].toDouble(), plain["before"].toDouble());
        // ...and the earlier file of that key has gone
        QVERIFY(!QFile::exists(QUrl(r["file"].toString()).toLocalFile()));
    }

    void softened()
    {
        // Half black, half white: softening leaves greys in between
        QImage image(200, 100, QImage::Format_RGB32);
        image.fill(Qt::black);
        QPainter(&image).fillRect(100, 0, 100, 100, Qt::white);
        const QString path = picture("halves.png", image);
        const QVariantMap r = prepared({{"path", path}, {"key", "soft"}, {"width", 200}, {"height", 100}, {"page", "#000000"}, {"text", "#FFFFFF"},
                                        {"fade", 0}, {"soften", 8}, {"adaptive", false}});
        const QImage made = resultImage(r);
        QVERIFY(!made.isNull());
        const int middle = qGray(made.pixel(100, 50));
        QVERIFY2(middle > 40 && middle < 215, qPrintable(QString::number(middle)));
        QCOMPARE(qGray(made.pixel(5, 50)), 0);
        QCOMPARE(qGray(made.pixel(195, 50)), 255);
    }

    void sameRequestSameFile()
    {
        const QString path = picture("plain.png", filled(64, 48, QColor("#C08040")));
        const QVariantMap request{{"path", path}, {"key", "same"}, {"width", 100}, {"height", 80}, {"page", "#202020"}, {"text", "#F0F0F0"}, {"fade", 0.5}};
        const QVariantMap first = prepared(request), second = prepared(request);
        QVERIFY(!first.isEmpty());
        QCOMPARE(second, first);
        QVERIFY(QFile::exists(QUrl(second["file"].toString()).toLocalFile()));
    }

    void newerRequestWins()
    {
        const QString path = picture("big plain.png", filled(1600, 1200, QColor("#4080C0")));
        QSignalSpy done(m_tools, &SchemeTools::prepared), failed(m_tools, &SchemeTools::failed);
        QVariantMap request{{"path", path}, {"key", "newer"}, {"width", 1200}, {"height", 800}, {"page", "#101010"}, {"text", "#FFFFFF"}, {"soften", 12}};
        const QString older = m_tools->prepare(request);
        request["fade"] = 0.4;
        const QString newer = m_tools->prepare(request);
        QVERIFY(older != newer);
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 60000);
        QTest::qWait(500);
        QCOMPARE(done.size(), 1);
        QCOMPARE(failed.size(), 0);
        QCOMPARE(done.first().first().toString(), newer);
    }

    void fits()
    {
        // A wide red picture: "fit" leaves page-coloured bands above and below
        const QString wide = picture("wide.png", filled(200, 100, QColor("#C04040")));
        const QVariantMap base{{"page", "#000000"}, {"text", "#FFFFFF"}, {"fade", 0}, {"adaptive", false}};
        QVariantMap r = base;
        r.insert({{"path", wide}, {"key", "fit"}, {"width", 300}, {"height", 300}, {"fit", "fit"}});
        QImage made = resultImage(prepared(r));
        QCOMPARE(made.size(), QSize(300, 300));
        QCOMPARE(QColor(made.pixel(150, 5)), QColor("#000000"));
        QCOMPARE(QColor(made.pixel(150, 150)), QColor("#C04040"));
        // "fill" covers the page
        r["fit"] = "fill";
        r["width"] = 200;
        r["height"] = 200;
        made = resultImage(prepared(r));
        QCOMPARE(made.size(), QSize(200, 200));
        QCOMPARE(QColor(made.pixel(1, 1)), QColor("#C04040"));
        QCOMPARE(QColor(made.pixel(198, 198)), QColor("#C04040"));
        // "centre": the picture as it is, in the middle
        const QString small = picture("small.png", filled(100, 100, QColor("#40C040")));
        r["path"] = small;
        r["fit"] = "centre";
        r["width"] = 300;
        r["height"] = 200;
        made = resultImage(prepared(r));
        QCOMPARE(made.size(), QSize(300, 200));
        QCOMPARE(QColor(made.pixel(5, 5)), QColor("#000000"));
        QCOMPARE(QColor(made.pixel(150, 100)), QColor("#40C040"));
        // "tile": the picture itself, at most 1024 pixels across
        r["path"] = picture("huge.png", filled(2000, 1000, QColor("#4040C0")));
        r["fit"] = "tile";
        const QVariantMap tiled = prepared(r);
        QCOMPARE(QSize(tiled["width"].toInt(), tiled["height"].toInt()), QSize(1024, 512));
        QCOMPARE(resultImage(tiled).size(), QSize(1024, 512));
    }

    void mono()
    {
        // A black box on white: its edges become white lines on black
        QImage image(300, 200, QImage::Format_RGB32);
        image.fill(Qt::white);
        QPainter(&image).fillRect(100, 50, 100, 100, Qt::black);
        const QString path = picture("box.png", image);
        QVariantMap request{{"path", path}, {"key", "mono"}, {"width", 300}, {"height", 200}, {"page", "#000000"}, {"text", "#FFFFFF"},
                            {"fade", 0}, {"mono", true}, {"adaptive", false}};
        QImage made = resultImage(prepared(request));
        QVERIFY(!made.isNull());
        int lit = 0;
        for (int y = 0; y < made.height(); ++y)
            for (int x = 0; x < made.width(); ++x) {
                const QRgb p = made.pixel(x, y);
                for (const int c : {qRed(p), qGreen(p), qBlue(p)}) QVERIFY(c <= 16 || c >= 239);
                lit += qGray(p) > 128;
            }
        QVERIFY(lit > 300);                         // the box's outline
        QVERIFY(lit < made.width() * made.height() / 5);
        // With the adaptive step the lines dim until white text reads on them: still greys, two of them
        request["adaptive"] = true;
        const QVariantMap r = prepared(request);
        QVERIFY(r["minContrast"].toDouble() >= 4.5);
        made = resultImage(r);
        QSet<QRgb> shades;
        for (int y = 0; y < made.height(); ++y)
            for (int x = 0; x < made.width(); ++x) {
                const QRgb p = made.pixel(x, y);
                QVERIFY(qRed(p) == qGreen(p) && qGreen(p) == qBlue(p));
                shades.insert(p);
            }
        QVERIFY(shades.size() <= 2);
    }

    void failures()
    {
        QString why;
        QVERIFY(prepared({{"path", m_dir.filePath("missing.png")}, {"key", "f"}, {"width", 10}, {"height", 10}}, &why).isEmpty());
        QVERIFY(!why.isEmpty());
        const QString fake = m_dir.filePath("not a picture.png");
        QFile f(fake);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("these are words, not pixels");
        f.close();
        why.clear();
        QVERIFY(prepared({{"path", fake}, {"key", "f"}, {"width", 10}, {"height", 10}}, &why).isEmpty());
        QVERIFY(!why.isEmpty());
        why.clear();
        QVERIFY(prepared({{"path", picture("ok.png", filled(10, 10, Qt::red))}, {"key", "f"}, {"width", 0}, {"height", 0}}, &why).isEmpty());
        QVERIFY(!why.isEmpty());
    }
};

int runPasteTests(int argc, char **argv);   // tst_paste.cpp

// The Terminal's one test program: these, then the paste checker's
int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    SchemeToolsTest schemes;
    const int failed = QTest::qExec(&schemes, argc, argv);
    return failed + runPasteTests(argc, argv);
}
#include "tst_schemetools.moc"
