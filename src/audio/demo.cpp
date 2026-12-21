// --screenshot: Zirah Audio as the AudioPlayer board shows it. A library of
// albums (rows only, in the throwaway home main.cpp makes; none of the files
// exist), covers painted here, playlists, a queue, a song "playing" at 1:35
// of 4:18 with its words, and the Sound panel's outputs. Nothing plays.
#include "artcache.h"
#include "audioapp.h"
#include "playlistfile.h"

#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QRandomGenerator>

#include <cmath>

namespace Audio
{
namespace
{
struct DemoAlbum
{
    QString title, artist, genre, codec;
    int year, bits, rate, bitrate;
    int scene;                 // 0 lake and mountains, 1 night sea, 2 aurora, 3 fog, 4 surf, 5 snow forest, 6 dusk lake, 7 deep blue, 8 sky
    QStringList songs;
    QList<int> lengths;        // seconds
};

// A cover: a small landscape, painted
QImage paintCover(int scene, int seed)
{
    const int S = 600;
    QImage img(S, S, QImage::Format_RGB32);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    QRandomGenerator rng(quint32(seed * 7919 + scene));
    struct Look { QColor skyTop, skyLow, far, near, water; bool stars, aurora, fog; };
    const Look looks[] = {
        {QColor("#8DB3D9"), QColor("#E4EEF6"), QColor("#9FB4C8"), QColor("#2E4A3E"), QColor("#7FA2C2"), false, false, true},
        {QColor("#04122A"), QColor("#0D3358"), QColor("#123A5C"), QColor("#071A2E"), QColor("#0A2742"), true, false, false},
        {QColor("#0B1B2E"), QColor("#1F4D4A"), QColor("#243B4A"), QColor("#0E1A14"), QColor("#16302E"), true, true, false},
        {QColor("#5E86B8"), QColor("#C9D8EA"), QColor("#7E97B8"), QColor("#3E5675"), QColor("#9DB4D0"), false, false, true},
        {QColor("#1E8FB8"), QColor("#7FD3E6"), QColor("#38B6D2"), QColor("#E9F2F5"), QColor("#2AA5C9"), false, false, false},
        {QColor("#A9B4BE"), QColor("#E3E7EA"), QColor("#8C979F"), QColor("#4B565C"), QColor("#B8C1C8"), false, false, true},
        {QColor("#4B5D7E"), QColor("#F2B279"), QColor("#4A4E5E"), QColor("#1E2128"), QColor("#C99070"), false, false, false},
        {QColor("#02275A"), QColor("#1F8FE0"), QColor("#0B4C9C"), QColor("#031C40"), QColor("#0A5FB0"), false, false, false},
        {QColor("#1E6FD9"), QColor("#9FD0FF"), QColor("#FFFFFF"), QColor("#E8F3FF"), QColor("#5FA8F0"), false, false, false},
    };
    const Look &l = looks[scene % 9];
    QLinearGradient sky(0, 0, 0, S * 0.62);
    sky.setColorAt(0, l.skyTop);
    sky.setColorAt(1, l.skyLow);
    p.fillRect(img.rect(), sky);
    if (l.stars)
        for (int i = 0; i < 90; ++i) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(255, 255, 255, 80 + rng.bounded(150)));
            const double r = 0.8 + rng.bounded(1.6);
            p.drawEllipse(QPointF(rng.bounded(S), rng.bounded(S * 0.5)), r, r);
        }
    if (l.aurora) {
        for (int band = 0; band < 3; ++band) {
            QPainterPath path;
            path.moveTo(0, S * (0.25 + band * 0.06));
            for (int x = 0; x <= S; x += 40) path.lineTo(x, S * (0.22 + band * 0.06) + 40 * std::sin(x / 90.0 + band));
            path.lineTo(S, S * 0.6);
            path.lineTo(0, S * 0.6);
            QLinearGradient g(0, S * 0.15, 0, S * 0.6);
            g.setColorAt(0, QColor(80, 255, 170, 0));
            g.setColorAt(0.4, QColor(80, 255, 170, 90 - band * 20));
            g.setColorAt(1, QColor(80, 255, 170, 0));
            p.fillPath(path, g);
        }
    }
    if (scene % 9 == 8) {
        // Clouds on a blue sky
        p.setPen(Qt::NoPen);
        for (int c = 0; c < 5; ++c) {
            const double cx = rng.bounded(S), cy = S * (0.35 + rng.bounded(0.45));
            for (int k = 0; k < 7; ++k) {
                p.setBrush(QColor(255, 255, 255, 230));
                const double r = 30 + rng.bounded(40);
                p.drawEllipse(QPointF(cx + rng.bounded(140) - 70, cy + rng.bounded(40) - 20), r * 1.3, r);
            }
        }
        return img;
    }
    if (scene % 9 == 4) {
        // Surf: sand, foam and sea from above
        p.fillRect(QRectF(0, 0, S * 0.45, S), QColor("#EAD9B8"));
        QPainterPath foam;
        foam.moveTo(S * 0.42, 0);
        for (int y = 0; y <= S; y += 30) foam.lineTo(S * 0.45 + 25 * std::sin(y / 60.0), y);
        foam.lineTo(S, S);
        foam.lineTo(S, 0);
        p.fillPath(foam, QColor(250, 252, 252));
        QPainterPath sea;
        sea.moveTo(S * 0.55, 0);
        for (int y = 0; y <= S; y += 30) sea.lineTo(S * 0.56 + 30 * std::sin(y / 70.0 + 1), y);
        sea.lineTo(S, S);
        sea.lineTo(S, 0);
        QLinearGradient g(S * 0.5, 0, S, 0);
        g.setColorAt(0, QColor("#33C2B9"));
        g.setColorAt(1, QColor("#0E6E9C"));
        p.fillPath(sea, g);
        return img;
    }
    if (scene % 9 == 7) {
        // Deep water, light from above
        for (int i = 0; i < 14; ++i) {
            QPainterPath ray;
            const double x = S * 0.5 + (i - 7) * 18;
            ray.moveTo(x, 0);
            ray.lineTo(x - 260 + i * 37, S);
            ray.lineTo(x - 230 + i * 37, S);
            ray.closeSubpath();
            p.fillPath(ray, QColor(180, 230, 255, 26));
        }
        return img;
    }
    auto ridge = [&](double base, double height, QColor colour, int step) {
        QPainterPath path;
        path.moveTo(0, S);
        double y = base;
        for (int x = 0; x <= S; x += step) {
            y = std::clamp(y + (rng.bounded(2.0) - 1.0) * height, base - height * 2.2, base + height * 0.6);
            path.lineTo(x, y);
        }
        path.lineTo(S, S);
        p.fillPath(path, colour);
    };
    const double horizon = S * 0.6;
    ridge(horizon - 90, 26, l.far, 30);
    ridge(horizon - 30, 16, l.near, 20);
    if (scene % 9 == 5) {
        // Snowy firs
        for (int i = 0; i < 26; ++i) {
            const double x = rng.bounded(S), h = 80 + rng.bounded(160), base = S * 0.75 + rng.bounded(S * 0.3);
            QPainterPath tree;
            tree.moveTo(x, base - h);
            tree.lineTo(x - h * 0.22, base);
            tree.lineTo(x + h * 0.22, base);
            tree.closeSubpath();
            p.fillPath(tree, QColor(60 + rng.bounded(30), 72 + rng.bounded(30), 78 + rng.bounded(30)));
        }
        p.fillRect(QRectF(0, S * 0.94, S, S * 0.06), QColor("#DDE3E7"));
        return img;
    }
    // Water, with the sky and hills mirrored in it
    QLinearGradient water(0, horizon, 0, S);
    water.setColorAt(0, l.water.lighter(115));
    water.setColorAt(1, l.water.darker(140));
    p.fillRect(QRectF(0, horizon, S, S - horizon), water);
    const QImage top = img.copy(0, int(horizon - 140), S, 140).mirrored(false, true);
    p.setOpacity(0.35);
    p.drawImage(QPointF(0, horizon), top);
    p.setOpacity(1);
    if (l.fog) {
        QLinearGradient fog(0, horizon - 60, 0, horizon + 30);
        fog.setColorAt(0, QColor(255, 255, 255, 0));
        fog.setColorAt(0.6, QColor(255, 255, 255, 140));
        fog.setColorAt(1, QColor(255, 255, 255, 0));
        p.fillRect(QRectF(0, horizon - 60, S, 90), fog);
    }
    return img;
}

QString keyFor(const QImage &img, int seed)
{
    QByteArray bytes;
    QBuffer buf(&bytes);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, "PNG");
    bytes += QByteArray::number(seed);
    return ArtCache::storeImage(img, bytes);
}

const QList<DemoAlbum> &albums()
{
    static const QList<DemoAlbum> list = {
        {"Slow Rivers", "Mira Vale", "Folk", "FLAC", 2024, 24, 96000, 0, 0,
         {"Headwaters", "Slow Rivers", "Willow Light", "Under the Bridge", "Stones", "Fen Road", "Lantern Boats", "The Delta"},
         {222, 258, 235, 302, 167, 271, 216, 370}},
        {"Harbour Lights", "The Lanterns", "Indie", "MP3", 2022, 0, 44100, 320, 1,
         {"Harbour Lights", "Tidewater", "Gulls", "Low Tide", "The Pier", "North Wind", "Lighthouse", "Home Port"}, {}},
        {"Northern Air", "North Coast Quartet", "Jazz", "FLAC", 2023, 16, 44100, 0, 2,
         {"Northern Air", "Polar Night", "Green Veil", "Slow Waltz", "Coldwater Blues", "Ice Field"}, {}},
        {"Morning Fog", "Juno Park", "Ambient", "AAC", 2021, 0, 44100, 256, 3,
         {"First Hour", "Morning Fog", "Mist on the Lake", "Grey Light", "Stillness"}, {}},
        {"Salt & Stone", "The Lanterns", "Indie", "Opus", 2020, 0, 48000, 160, 4,
         {"Salt", "Stone", "Breakers", "Foam", "Seaglass", "Shoreline", "Driftwood"}, {}},
        {"High Country", "Alex Rivera", "Country", "FLAC", 2019, 16, 44100, 0, 5,
         {"High Country", "Pine Road", "Snowline", "Timber", "Cabin Light", "The Pass"}, {}},
        {"First Light", "Mira Vale", "Folk", "FLAC", 2021, 24, 96000, 0, 6,
         {"First Light", "Dawn Chorus", "Over the Water", "Reeds", "Morning Song", "Clear Day", "Homeward"}, {}},
        {"Night Swim", "Juno Park", "Electronic", "MP3", 2023, 0, 44100, 320, 2,
         {"Night Swim", "Phosphor", "Undertow", "Northern Lights", "Midnight Pool", "Glow"}, {}},
        {"Glasshouse", "Paper Moons", "Pop", "AAC", 2024, 0, 44100, 256, 7,
         {"Glasshouse", "Blue Hour", "Prism", "Deep End", "Daylight", "Refraction", "Surface"}, {}},
        {"Open Sky", "North Coast Quartet", "Jazz", "DSD", 2022, 1, 2822400, 0, 8,
         {"Open Sky", "Cumulus", "Blue Afternoon", "High Wind", "Kites"}, {}},
        {"Winter Pines", "Alex Rivera", "Country", "FLAC", 2020, 16, 44100, 0, 5,
         {"Winter Pines", "Frost", "Long Night", "Chimney Smoke", "Snowfall"}, {}},
        {"Tide", "Paper Moons", "Pop", "AAC", 2021, 0, 44100, 256, 4,
         {"Tide", "Sandbar", "Swell", "Undercurrent", "Shells"}, {}},
        {"Cumulus", "Juno Park", "Ambient", "MP3", 2020, 0, 44100, 320, 8,
         {"Cumulus", "Altitude", "Drift", "Weather", "Haze"}, {}},
        {"Two Peaks", "The Lanterns", "Indie", "MP3", 2019, 0, 44100, 320, 6,
         {"Two Peaks", "Saddle", "Ridge Line", "Valley Floor", "Echo"}, {}},
        {"Aurora", "Mira Vale", "Folk", "FLAC", 2023, 24, 192000, 0, 2,
         {"Aurora", "Northward", "Green Fire", "Quiet Sky", "The Long Night", "Morning After"}, {}},
    };
    return list;
}
}

void AudioApp::setUpDemo(const QString &step)
{
    // Rows in a fresh library (main.cpp gave --screenshot a throwaway home)
    if (!m_library->db()) m_library->open();
    const QString music = Library::defaultMusicFolder();
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    QStringList slowRivers, everything;
    QHash<QString, QString> byTitle;
    int seed = 0;
    for (const DemoAlbum &a : albums()) {
        ++seed;
        const QString art = keyFor(paintCover(a.scene, seed), seed);
        for (int i = 0; i < a.songs.size(); ++i) {
            Song s;
            s.path = QStringLiteral("%1/%2/%3/%4 %5.%6").arg(music, a.artist, a.title).arg(i + 1, 2, 10, QLatin1Char('0')).arg(a.songs[i])
                         .arg(a.codec == QLatin1String("DSD") ? QStringLiteral("dsf") : a.codec == QLatin1String("FLAC") ? QStringLiteral("flac")
                              : a.codec == QLatin1String("MP3") ? QStringLiteral("mp3") : a.codec == QLatin1String("Opus") ? QStringLiteral("opus")
                                                                 : QStringLiteral("m4a"));
            s.title = a.songs[i];
            s.artist = a.artist;
            s.albumArtist = a.artist;
            s.album = a.title;
            s.genre = a.genre;
            s.composer = a.artist;
            s.year = a.year;
            s.track = i + 1;
            s.tracks = int(a.songs.size());
            s.disc = 1;
            s.discs = 1;
            s.length = i < a.lengths.size() ? a.lengths[i] : 150 + ((seed * 37 + i * 53) % 190);
            s.codec = a.codec;
            s.bits = a.bits;
            s.rate = a.rate;
            s.bitrate = a.bitrate;
            s.channels = 2;
            s.art = art;
            s.known = true;
            if (a.title == QLatin1String("Slow Rivers")) {
                s.rgAlbumGain = -6.2;
                s.rgTrackGain = -4.9 - (i % 4) * 0.97;
            }
            m_library->addDemoSong(s, now - seed * 86400 * 3, 30 << 20);
            if (a.title == QLatin1String("Slow Rivers")) slowRivers << s.path;
            everything << s.path;
            byTitle.insert(s.title, s.path);
        }
    }
    // Recordings: Zirah Recorder's, kept apart
    for (int i = 0; i < 3; ++i) {
        Song r;
        r.path = QStringLiteral("%1/Recordings/Recording 2026-12-0%2 at 14.2%3.opus").arg(music).arg(3 - i).arg(i);
        r.title = QFileInfo(r.path).completeBaseName();
        r.codec = QStringLiteral("Opus");
        r.rate = 48000;
        r.bitrate = 24;
        r.length = 300 + i * 410;
        r.known = true;
        m_library->addDemoSong(r, now - i * 86400, 1 << 20);
    }
    m_library->finishDemo();
    for (const QString &t : {QStringLiteral("Slow Rivers"), QStringLiteral("Stones"), QStringLiteral("Glasshouse")}) m_library->setLoved(byTitle.value(t), true);
    // Playlists, as files
    const QString lists = m_library->playlistsFolder();
    QDir().mkpath(lists);
    const struct { const char *name; int count; int from; } playlists[] = {{"Morning run", 24, 30}, {"Dinner", 31, 5}, {"Focus", 40, 40}, {"Road trip", 57, 0}};
    for (const auto &pl : playlists) {
        QStringList items;
        for (int i = 0; i < pl.count; ++i) items << everything.value((pl.from + i * 3) % everything.size());
        PlaylistFile::write(lists + QStringLiteral("/%1.m3u8").arg(QLatin1String(pl.name)), items);
    }
    m_library->refreshPlaylists();

    // Playing: Slow Rivers, 1:35 of 4:18, its words at the fourth line
    m_demoActive = true;
    m_demoPosition = 95;
    m_demoDuration = 258;
    QStringList queue = slowRivers.mid(1);
    QList<int> added;
    if (step == QLatin1String("Queue")) {
        queue.insert(3, byTitle.value(QStringLiteral("Night Swim")));
        added << 3;
        m_queue->setRepeat(QStringLiteral("all"));
    }
    setQueueFrom(QStringLiteral("Slow Rivers"));
    m_queue->setDemo(queue, 0, added);
    const QStringList words = {"The water knows the way to go", "It doesn't hurry, doesn't slow", "I followed it past the old mill",
                               "And found the morning standing still", "Slow rivers, carry me home", "Over the stones, over the stones",
                               "Slow rivers, carry me home", "Where the light is low"};
    QList<Lyrics::Line> lines;
    for (int i = 0; i < words.size(); ++i) lines << Lyrics::Line{60.0 + i * 12, QString(words[i]).replace(u'\'', QChar(0x2019))};
    m_lyrics->setDemo(lines, QStringLiteral("Slow Rivers.lrc"), 3);
    updateNowPlaying();
    emit playingChanged();
    emit positionChanged();
    emit durationChanged();

    // The Sound panel: headphones chosen, two Cast devices, "Mine" on the equalizer, by album, a sleep timer
    m_player->setDemoDevices({QVariantMap{{"name", "auto"}, {"description", tr("Same as the computer")}, {"kind", "computer"}},
                              QVariantMap{{"name", "pipewire/alsa_output.pci-0000_00_1f.3.analog-stereo"}, {"description", tr("This computer's speakers")}, {"kind", "speakers"}},
                              QVariantMap{{"name", "pipewire/bluez_output.00_1B_66_A1_B2_C3.1"}, {"description", tr("Headphones")}, {"kind", "bluetooth"}}},
                             QStringLiteral("pipewire/bluez_output.00_1B_66_A1_B2_C3.1"));
    m_cast->setDemoDevices({QVariantMap{{"id", "tv"}, {"name", "Living Room TV"}, {"model", "Google TV Streamer"}, {"group", false}, {"speaker", false}},
                            QVariantMap{{"id", "kitchen"}, {"name", "Kitchen speaker"}, {"model", "Nest Audio"}, {"group", false}, {"speaker", true}}});
    m_player->setEqBands({3.0, 2.5, 1.5, 0.5, -0.5, -0.5, 0.5, 1.5, 2.5, 3.0});
    m_player->setReplayGain(QStringLiteral("album"));
    m_player->setVolume(70);
    if (step == QLatin1String("Sound")) m_sleep->startMinutes(30);
}
}
