#include "selftest.h"

#include "artcache.h"
#include "audioapp.h"
#include "castlink.h"
#include "library.h"
#include "lyrics.h"
#include "models.h"
#include "mpris.h"
#include "player.h"
#include "playlistfile.h"
#include "queue.h"
#include "samples.h"
#include "scanclient.h"
#include "sleeptimer.h"
#include "tageditor.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRandomGenerator>
#include <QTimer>
#include <QUrl>

#include <cmath>
#include <cstdio>

namespace Audio
{
namespace
{
int g_pass = 0, g_fail = 0;

void check(const QString &name, bool ok, const QString &detail = QString())
{
    (ok ? g_pass : g_fail)++;
    std::printf("%s  %s%s\n", ok ? "pass" : "FAIL", qPrintable(name), detail.isEmpty() ? "" : qPrintable(QStringLiteral("  (") + detail + u')'));
    std::fflush(stdout);
}

bool ffmpeg(const QStringList &args, QString *err = nullptr)
{
    QProcess p;
    p.start(QStringLiteral("ffmpeg"), QStringList{"-hide_banner", "-loglevel", "error", "-nostdin", "-y"} + args);
    if (!p.waitForFinished(120000)) return false;
    if (err) *err = QString::fromUtf8(p.readAllStandardError()).left(300);
    return p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
}

void writeFile(const QString &path, const QByteArray &bytes)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) f.write(bytes);
}

bool near(double a, double b, double tolerance) { return std::isfinite(a) && std::isfinite(b) && std::abs(a - b) <= tolerance; }

QString num(double v, int decimals = 2) { return QString::number(v, 'f', decimals); }

struct Format
{
    QString name, file;
    QStringList codec;   // ffmpeg's arguments; empty: made by hand (samples.h)
    QString scanned;     // the codec the scanner should name
};
}

int runSelfTest(const QString &folder)
{
    QDir().mkpath(folder);
    const QString d = QDir(folder).absolutePath();
    // A home of its own: settings, library, covers and the queue all go there
    const QString home = d + QStringLiteral("/home");
    QDir(home).removeRecursively();
    QDir().mkpath(home);
    qputenv("HOME", QFile::encodeName(home));
    qputenv("XDG_CONFIG_HOME", QFile::encodeName(home + QStringLiteral("/.config")));
    qputenv("XDG_DATA_HOME", QFile::encodeName(home + QStringLiteral("/.local/share")));
    qputenv("XDG_CACHE_HOME", QFile::encodeName(home + QStringLiteral("/.cache")));
    qputenv("XDG_STATE_HOME", QFile::encodeName(home + QStringLiteral("/.local/state")));
    const QString music = home + QStringLiteral("/Music");
    const QString albumDir = music + QStringLiteral("/Zirah Test Band/Selftest Album");
    const QString gaplessDir = music + QStringLiteral("/Zirah Test Band/Gapless");
    const QString loudDir = music + QStringLiteral("/Zirah Test Band/Loudness Test");
    const QString outsideDir = d + QStringLiteral("/outside");
    QDir(outsideDir).removeRecursively();
    for (const QString &dir : {albumDir, gaplessDir, loudDir, music + QStringLiteral("/Recordings"), music + QStringLiteral("/Playlists"), outsideDir})
        QDir().mkpath(dir);
    std::printf("Zirah Audio self-test, in %s\n", qPrintable(d));
    std::printf("scanner: %s\n", qPrintable(ScanClient::program()));

    // ---- sample files, one per format ----------------------------------------------------------
    const QList<Format> formats = {
        {"MP3", "01 mp3.mp3", {"-c:a", "libmp3lame", "-b:a", "128k"}, "MP3"},
        {"AAC", "02 aac.m4a", {"-c:a", "aac", "-b:a", "128k"}, "AAC"},
        {"ALAC", "03 alac.m4a", {"-c:a", "alac"}, "ALAC"},
        {"FLAC", "04 flac.flac", {"-c:a", "flac"}, "FLAC"},
        {"WAV", "05 wav.wav", {"-c:a", "pcm_s16le"}, "WAV"},
        {"AIFF", "06 aiff.aiff", {"-c:a", "pcm_s16be"}, "AIFF"},
        {"Ogg Vorbis", "07 vorbis.ogg", {"-c:a", "libvorbis", "-q:a", "3"}, "Vorbis"},
        {"Opus", "08 opus.opus", {"-c:a", "libopus", "-b:a", "96k"}, "Opus"},
        {"WMA", "09 wma.wma", {"-c:a", "wmav2", "-b:a", "128k"}, "WMA"},
        {"WavPack", "10 wavpack.wv", {"-c:a", "wavpack"}, "WavPack"},
        {"APE", "11 ape.ape", {}, "Monkey's Audio"},
        {"DSF", "12 dsd.dsf", {}, "DSD"},
        {"DFF", "13 dsd.dff", {}, "DSD"},
    };
    auto pathOf = [&albumDir](const Format &f) { return albumDir + u'/' + f.file; };
    auto sine = [](double freq, double seconds) {
        return QStringList{"-f", "lavfi", "-i", QStringLiteral("sine=frequency=%1:sample_rate=44100:duration=%2").arg(freq).arg(seconds), "-ac", "2"};
    };
    const bool haveFfmpeg = ffmpeg({"-version"});
    check(QStringLiteral("ffmpeg is there (to make samples)"), haveFfmpeg);
    for (int i = 0; i < formats.size(); ++i) {
        const Format &f = formats[i];
        bool ok;
        QString err;
        if (f.codec.isEmpty()) {
            if (f.name == QLatin1String("APE")) ok = Samples::writeApe(pathOf(f), 2.0);
            else if (f.name == QLatin1String("DSF")) ok = Samples::writeDsf(pathOf(f), 2.0, 440);
            else ok = Samples::writeDff(pathOf(f), 2.0, 550);
            err = QStringLiteral("written by hand");
        } else {
            ok = ffmpeg(sine(220 + 40 * i, 2) + f.codec + QStringList{pathOf(f)}, &err);
            if (ok) err.clear();
        }
        check(QStringLiteral("make %1 (%2)").arg(f.name, f.file), ok && QFileInfo(pathOf(f)).size() > 0, err);
    }
    const QString g1 = gaplessDir + QStringLiteral("/g1.flac"), g2 = gaplessDir + QStringLiteral("/g2.flac"), g3 = gaplessDir + QStringLiteral("/g3.flac");
    for (const QString &g : {g1, g2, g3}) ffmpeg(sine(300 + 100 * QStringList{g1, g2, g3}.indexOf(g), 1.5) + QStringList{"-c:a", "flac", g});
    const QString loud = loudDir + QStringLiteral("/loud.flac"), quiet = loudDir + QStringLiteral("/quiet.flac");
    ffmpeg({"-f", "lavfi", "-i", "aevalsrc=0.5*sin(2*PI*440*t)|0.5*sin(2*PI*440*t):s=44100:d=6", "-c:a", "flac", loud});
    ffmpeg({"-f", "lavfi", "-i", "aevalsrc=0.1*sin(2*PI*440*t)|0.1*sin(2*PI*440*t):s=44100:d=6", "-c:a", "flac", quiet});
    const QString recording = music + QStringLiteral("/Recordings/Recording 2026-12-03 at 14.22.opus");
    ffmpeg(sine(200, 2) + QStringList{"-c:a", "libopus", "-b:a", "24k", recording});
    QFile::copy(recording, music + QStringLiteral("/Recordings/.Recording 2026-12-03 at 15.00.opus.part"));   // being recorded: hidden
    const QString outside = outsideDir + QStringLiteral("/elsewhere.mp3");
    ffmpeg(sine(330, 2) + QStringList{"-c:a", "libmp3lame", outside});
    // A file that isn't what its name says
    QByteArray junk(8192, '\0');
    for (char &c : junk) c = char(QRandomGenerator::global()->bounded(256));
    writeFile(music + QStringLiteral("/Odd/broken.mp3"), junk);

    // ---- tags written and read back, in each format ----------------------------------------------
    const QByteArray cover = Samples::coverJpeg(600, 210);
    writeFile(d + QStringLiteral("/cover.jpg"), cover);
    for (int i = 0; i < formats.size(); ++i) {
        const Format &f = formats[i];
        const QVariantMap tags{{"title", f.name + QStringLiteral(" sample")}, {"artist", "Zirah Test Band"}, {"album", "Selftest Album"},
                               {"albumArtist", "Zirah Test Band"}, {"track", i + 1}, {"tracks", int(formats.size())}, {"disc", 1}, {"discs", 1},
                               {"year", 2026}, {"genre", "Ambient"}, {"composer", "A. Composer"}, {"comment", "Made by the self-test"},
                               {"lyrics", "First words\nSecond words"}};
        QString why;
        const bool wrote = TagEditor::write(pathOf(f), tags, &cover, &why);
        check(QStringLiteral("write tags and cover: %1").arg(f.name), wrote, why);
        const QVariantMap back = TagEditor::read(pathOf(f));
        const bool same = back.value("title").toString() == tags.value("title").toString() && back.value("track").toInt() == i + 1
                          && back.value("tracks").toInt() == formats.size() && back.value("year").toInt() == 2026
                          && back.value("genre").toString() == QLatin1String("Ambient") && back.value("albumArtist").toString() == QLatin1String("Zirah Test Band")
                          && back.value("lyrics").toString().startsWith(QLatin1String("First words"));
        check(QStringLiteral("read tags back: %1").arg(f.name), same,
              QStringLiteral("title “%1”, track %2/%3, year %4, %5 picture(s)").arg(back.value("title").toString()).arg(back.value("track").toInt())
                  .arg(back.value("tracks").toInt()).arg(back.value("year").toInt()).arg(back.value("pictures").toInt()));
    }
    int n = 0;
    for (const QString &g : {g1, g2, g3})
        TagEditor::write(g, {{"title", QStringLiteral("Gapless %1").arg(++n)}, {"artist", "Zirah Test Band"}, {"album", "Gapless"}, {"track", n}}, nullptr, nullptr);
    TagEditor::write(loud, {{"title", "Loud"}, {"artist", "Zirah Test Band"}, {"album", "Loudness Test"}, {"track", 1}}, nullptr, nullptr);
    TagEditor::write(quiet, {{"title", "Quiet"}, {"artist", "Zirah Test Band"}, {"album", "Loudness Test"}, {"track", 2}}, nullptr, nullptr);
    TagEditor::write(outside, {{"title", "Somewhere else"}, {"artist", "Visitor"}, {"album", "Away"}}, &cover, nullptr);
    const QString flac = pathOf(formats[3]), mp3 = pathOf(formats[0]), ogg = pathOf(formats[6]), wv = pathOf(formats[9]), aac = pathOf(formats[1]);
    writeFile(albumDir + QStringLiteral("/04 flac.lrc"), "[ti:FLAC sample]\n[offset:+200]\n[00:00.50][00:01.50]Hello <00:00.70>there\n[00:01.00]Middle line\n");

    // ---- the library: first scan, through the sealed scanner ---------------------------------------
    AudioApp::setPersist(true);   // into the test's own home
    AudioApp *app = AudioApp::instance();
    Library *lib = app->library();
    Player *player = app->player();
    QueueModel *queue = app->queue();
    check(QStringLiteral("library: opened"), lib->open(), lib->error());
    lib->setFolders({music});
    QElapsedTimer timer;
    timer.start();
    lib->start();
    const bool scanned = lib->waitForScans(240000);
    check(QStringLiteral("library: first scan"), scanned, QStringLiteral("%1 ms").arg(timer.elapsed()));
    check(QStringLiteral("library: songs counted"), lib->songCount() == int(formats.size()) + 3 + 2 + 1,
          QStringLiteral("%1 songs (13 formats, 3 gapless, 2 loudness, 1 broken)").arg(lib->songCount()));
    check(QStringLiteral("library: recordings apart, the hidden one left out"), lib->recordingCount() == 1, QString::number(lib->recordingCount()));
    for (int i = 0; i < formats.size(); ++i) {
        const Format &f = formats[i];
        const Song s = lib->song(pathOf(f));
        const bool tagsOk = s.id > 0 && s.title == f.name + QStringLiteral(" sample") && s.artist == QLatin1String("Zirah Test Band")
                            && s.album == QLatin1String("Selftest Album") && s.track == i + 1 && s.year == 2026 && s.genre == QLatin1String("Ambient");
        check(QStringLiteral("scanned: %1").arg(f.name), tagsOk && s.length > 1.5 && s.codec == f.scanned,
              QStringLiteral("%1 · %2 s · %3").arg(s.codec, num(s.length), qualityText(s)));
        const bool art = !s.art.isEmpty() && ArtCache::has(s.art);
        check(QStringLiteral("cover art: %1").arg(f.name), art, s.art.left(12));
    }
    {
        const Song s = lib->song(flac);
        const QImage big(ArtCache::file(s.art, 512)), small(ArtCache::file(s.art, 128));
        check(QStringLiteral("cover art cached at 512 and 128 px"), big.size() == QSize(512, 512) && small.size() == QSize(128, 128),
              QStringLiteral("%1×%2, %3×%4").arg(big.width()).arg(big.height()).arg(small.width()).arg(small.height()));
        check(QStringLiteral("lyrics from the tags kept"), lib->lyricsOf(mp3) == QLatin1String("First words\nSecond words"));
        check(QStringLiteral("a broken file listed by its name"), lib->song(music + QStringLiteral("/Odd/broken.mp3")).title == QLatin1String("broken"));
    }
    {
        AlbumsModel albums;
        albums.reload();
        QVariantMap selftest;
        for (int i = 0; i < albums.count(); ++i)
            if (albums.get(i).value("title") == QLatin1String("Selftest Album")) selftest = albums.get(i);
        check(QStringLiteral("albums: Selftest Album, 13 songs, with a cover"),
              selftest.value("songs").toInt() == formats.size() && !selftest.value("artUrl").toString().isEmpty(),
              QStringLiteral("%1 albums; badge “%2”").arg(albums.count()).arg(selftest.value("badge").toString()));
        ArtistsModel artists;
        artists.reload();
        check(QStringLiteral("artists: one album artist"), artists.count() == 2 && artists.get(0).value("name").toString().contains(QLatin1String("Zirah")),
              QStringLiteral("%1 artists").arg(artists.count()));
        SongsModel songs;
        songs.setSort(QStringLiteral("name"));
        songs.reload();
        SongsModel recordings;
        recordings.setSource(QStringLiteral("recordings"));
        recordings.reload();
        check(QStringLiteral("songs and recordings lists"), songs.count() == lib->songCount() && recordings.count() == 1,
              QStringLiteral("%1 songs, %2 recordings").arg(songs.count()).arg(recordings.count()));
        {
            const QString total = recordings.totalText();
            const QString who = recordings.data(recordings.index(0), SongsModel::ArtistRole).toString();
            check(QStringLiteral("recordings list: its own words"), total == QStringLiteral("1 recording · 2 s") && who == QLatin1String("Recording"),
                  total + QStringLiteral(" / ") + who);
        }
        SongsModel byLength;
        byLength.setSort(QStringLiteral("length"));
        byLength.setDescending(true);
        byLength.reload();
        check(QStringLiteral("sorting by length"), byLength.count() > 2 && byLength.get(0).value("length").toDouble() >= byLength.get(1).value("length").toDouble(),
              QStringLiteral("first %1").arg(byLength.get(0).value("title").toString()));
    }

    // ---- search (FTS5) ------------------------------------------------------------------------------
    {
        const QVariantMap r = lib->search(QStringLiteral("zirah tes"));
        check(QStringLiteral("search: “zirah tes” finds the band"), r.value("songs").toList().size() > 0 && r.value("artists").toList().size() == 1,
              QStringLiteral("%1 songs, %2 albums, %3 artists").arg(r.value("songs").toList().size()).arg(r.value("albums").toList().size()).arg(r.value("artists").toList().size()));
        SongsModel found;
        found.setSource(QStringLiteral("search"));
        found.setKey(QStringLiteral("flac sam"));
        found.reload();
        check(QStringLiteral("search: “flac sam” → the FLAC sample"), found.count() == 1 && found.get(0).value("path").toString() == flac,
              QString::number(found.count()));
        found.setKey(QStringLiteral("ambient"));
        found.reload();
        check(QStringLiteral("search: by genre"), found.count() == formats.size(), QString::number(found.count()));
        found.setKey(QStringLiteral("gapless 2"));
        found.reload();
        check(QStringLiteral("search: two words"), found.count() == 1, QString::number(found.count()));
        found.setKey(QStringLiteral("zzzqqq"));
        found.reload();
        check(QStringLiteral("search: nothing found"), found.count() == 0);
    }

    // ---- the scanner's walls ------------------------------------------------------------------------
    {
        QProcess p;
        p.setProcessChannelMode(QProcess::MergedChannels);
        p.start(ScanClient::program(), {QStringLiteral("--check-sandbox"), QStringLiteral("--root"), music});
        p.waitForFinished(30000);
        const QString out = QString::fromUtf8(p.readAll());
        const bool ok = p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
        check(QStringLiteral("scanner sealed: no write, exec or socket (--check-sandbox)"), ok, out.section(u'\n', 1, 1).trimmed());
        if (!ok) std::printf("%s\n", qPrintable(out));
    }

    // ---- lyrics -------------------------------------------------------------------------------------
    {
        const QList<Lyrics::Line> lines = Lyrics::parseLrc(QStringLiteral(
            "[ti:Test]\n[offset:+500]\n[00:01.00][00:05.00]First line\n[00:02.50]Second <00:02.80>line with <00:03.00>words\n[00:04.00]\n[01:00.5]Late line\n"));
        check(QStringLiteral("lyrics: lines and repeated times"), lines.size() == 5, QString::number(lines.size()));
        const bool timing = lines.size() == 5 && near(lines[0].time, 0.5, 1e-6) && lines[1].text == QLatin1String("Second line with words")
                            && near(lines[1].time, 2.0, 1e-6) && near(lines[3].time, 4.5, 1e-6) && near(lines[4].time, 60.0, 1e-6);
        check(QStringLiteral("lyrics: offset applied, word times left out"), timing,
              lines.size() > 1 ? QStringLiteral("“%1” at %2").arg(lines[1].text, num(lines[1].time)) : QString());
        check(QStringLiteral("lyrics: the line now"),
              Lyrics::lineAt(lines, 0.4) == -1 && Lyrics::lineAt(lines, 0.6) == 0 && Lyrics::lineAt(lines, 2.1) == 1 && Lyrics::lineAt(lines, 4.6) == 3
                  && Lyrics::lineAt(lines, 100) == 4);
        Lyrics fromFile;
        fromFile.load(flac, QStringLiteral("ignored"));
        fromFile.setPosition(1.2);
        check(QStringLiteral("lyrics: the .lrc beside the song"), fromFile.source() == QLatin1String("file") && fromFile.synced() && fromFile.lines().size() == 3
                                                                      && fromFile.current() == 1,
              QStringLiteral("line %1: %2").arg(fromFile.current()).arg(fromFile.lines().value(fromFile.current()).toMap().value("text").toString()));
        Lyrics fromTags;
        fromTags.load(mp3, lib->lyricsOf(mp3));
        check(QStringLiteral("lyrics: else the words in the tags"), fromTags.source() == QLatin1String("tags") && !fromTags.synced() && fromTags.lines().size() == 2);
    }

    // ---- playlists ----------------------------------------------------------------------------------
    {
        writeFile(music + QStringLiteral("/Playlists/Old.m3u"),
                  QByteArray("#EXTM3U\n#EXTINF:2,Caf\xe9 song\n../Zirah Test Band/Selftest Album/01 mp3.mp3\nhttp://example.com/x.mp3\n"
                             "../Zirah Test Band/Selftest Album/04 flac.flac\n"));
        writeFile(music + QStringLiteral("/Playlists/Party.pls"),
                  QStringLiteral("[playlist]\nFile2=%1\nFile1=%2\nNumberOfEntries=2\n").arg(g2, g1).toUtf8());
        const QStringList old = lib->playlistPaths(music + QStringLiteral("/Playlists/Old.m3u"));
        check(QStringLiteral("playlist: .m3u read (web address left out)"), old == QStringList{mp3, flac}, old.join(QStringLiteral(", ")));
        const QStringList party = lib->playlistPaths(music + QStringLiteral("/Playlists/Party.pls"));
        check(QStringLiteral("playlist: .pls read in its numbers' order"), party == QStringList{g1, g2});
        const QString made = lib->createPlaylist(QStringLiteral("Road trip"), {mp3, flac, g1});
        QFile f(made);
        f.open(QIODevice::ReadOnly);
        const QByteArray text = f.readAll();
        f.close();
        check(QStringLiteral("playlist: created as .m3u8"), made.endsWith(QLatin1String("/Playlists/Road trip.m3u8")) && text.startsWith("#EXTM3U")
                                                               && text.contains("../Zirah Test Band/Selftest Album/01 mp3.mp3") && text.contains("#EXTINF:2,Zirah Test Band - MP3 sample"));
        const QString renamed = lib->renamePlaylist(made, QStringLiteral("Road trip 2"));
        check(QStringLiteral("playlist: renamed"), QFileInfo::exists(renamed) && !QFileInfo::exists(made), QFileInfo(renamed).fileName());
        lib->addToPlaylist(renamed, {g2});
        lib->movePlaylistItem(renamed, 3, 0);
        lib->removeFromPlaylist(renamed, 1);
        const QStringList now = lib->playlistPaths(renamed);
        check(QStringLiteral("playlist: add, reorder, remove"), now == QStringList{g2, flac, g1}, now.join(QStringLiteral(", ")));
        lib->addToPlaylist(music + QStringLiteral("/Playlists/Old.m3u"), {g3});
        check(QStringLiteral("playlist: an old .m3u changed becomes .m3u8"),
              QFileInfo::exists(music + QStringLiteral("/Playlists/Old.m3u8")) && !QFileInfo::exists(music + QStringLiteral("/Playlists/Old.m3u"))
                  && lib->playlistPaths(music + QStringLiteral("/Playlists/Old.m3u8")).size() == 3);
        PlaylistsModel lists;
        lists.reload();
        check(QStringLiteral("playlists listed"), lists.count() == 3, QString::number(lists.count()));
        SongsModel inList;
        inList.setSource(QStringLiteral("playlist"));
        inList.setKey(renamed);
        inList.reload();
        check(QStringLiteral("a playlist's songs in its order"), inList.count() == 3 && inList.get(0).value("title").toString() == QLatin1String("Gapless 2"));
        check(QStringLiteral("playlist: deleted"), lib->deletePlaylist(renamed) && !QFileInfo::exists(renamed));
    }

    // ---- many songs edited at once ------------------------------------------------------------------
    {
        TagEditor ed;
        ed.setPaths({mp3, flac, ogg});
        const QVariantMap fields = ed.fields();
        check(QStringLiteral("tag editor: shared and mixed fields"),
              fields.value("title").toMap().value("mixed").toBool() && !fields.value("album").toMap().value("mixed").toBool()
                  && fields.value("album").toMap().value("value").toString() == QLatin1String("Selftest Album"));
        ed.set(QStringLiteral("genre"), QStringLiteral("Downtempo"));
        const bool saved = ed.save();
        lib->waitForScans(60000);
        const bool all = lib->song(mp3).genre == QLatin1String("Downtempo") && lib->song(flac).genre == QLatin1String("Downtempo")
                         && lib->song(ogg).genre == QLatin1String("Downtempo") && lib->song(aac).genre == QLatin1String("Ambient");
        check(QStringLiteral("tag editor: a field written to three songs, read again"), saved && all, ed.error());
        TagEditor one;
        one.setPaths({wv});
        one.removeArt();
        one.save();
        lib->waitForScans(60000);
        check(QStringLiteral("tag editor: cover removed"), lib->song(wv).art.isEmpty() && TagEditor::read(wv).value("pictures").toInt() == 0);
    }

    // ---- every format plays ---------------------------------------------------------------------------
    // Playing: this file (mpv's news of the one before may still be on its way), with sound coming
    auto waitPlaying = [&](const QString &path, int ms) {
        return player->waitFor([&] {
            return player->path() == path && player->loaded() && player->duration() > 0 && (player->position() > 0.25 || player->ended());
        }, ms);
    };
    auto waitLoaded = [&](int ms) { return waitPlaying(queue->currentPath(), ms); };
    for (const Format &f : formats) {
        app->play({pathOf(f)});
        const bool ok = waitPlaying(pathOf(f), 10000);
        check(QStringLiteral("plays: %1").arg(f.name), ok && player->error().isEmpty(),
              QStringLiteral("%1, %2 Hz, %3 s %4").arg(player->format().value("codec").toString()).arg(player->format().value("rate").toInt())
                  .arg(num(player->duration())).arg(player->error()));
    }

    // ---- gapless, in order; plays counted ------------------------------------------------------------
    {
        QStringList order;
        auto c = QObject::connect(player, &Player::fileChanged, player, [&] {
            if (!player->path().isEmpty()) order << QFileInfo(player->path()).fileName();
        });
        app->play({g1, g2, g3});
        const bool ended = player->waitFor([&] { return player->ended(); }, 15000);
        QObject::disconnect(c);
        check(QStringLiteral("gapless: the queue played in order to its end"), ended && order == QStringList{"g1.flac", "g2.flac", "g3.flac"},
              order.join(QStringLiteral(" → ")));
        check(QStringLiteral("gapless: mpv set for it"), player->mpvProperty(QStringLiteral("gapless-audio")).toString() == QLatin1String("weak")
                                                             && player->mpvProperty(QStringLiteral("prefetch-playlist")).toBool());
        player->waitFor([] { return false; }, 300);
        check(QStringLiteral("plays counted (in the library only)"), lib->song(g1).plays == 1 && lib->song(g2).plays == 1 && lib->song(g3).plays == 1,
              QStringLiteral("%1, %2, %3").arg(lib->song(g1).plays).arg(lib->song(g2).plays).arg(lib->song(g3).plays));
        SongsModel most;
        most.setSource(QStringLiteral("mostPlayed"));
        most.reload();
        check(QStringLiteral("most played list"), most.count() == 3, QString::number(most.count()));
    }

    // ---- the queue ------------------------------------------------------------------------------------
    QStringList five;
    for (int i = 0; i < 5; ++i) five << pathOf(formats[i]);
    {
        app->play(five, 0);
        waitLoaded(5000);
        queue->playNext({g1});
        check(QStringLiteral("queue: play next"), queue->paths().value(1) == g1 && queue->count() == 6);
        queue->add({g2});
        check(QStringLiteral("queue: add"), queue->paths().last() == g2 && queue->count() == 7);
        queue->move(6, 2);
        check(QStringLiteral("queue: reorder"), queue->paths().value(2) == g2);
        queue->remove(2);
        check(QStringLiteral("queue: remove"), queue->count() == 6 && !queue->paths().contains(g2));
        const QStringList before = queue->paths();
        const QString current = queue->currentPath();
        queue->setShuffle(true);
        check(QStringLiteral("queue: shuffle keeps the song playing first"),
              queue->currentIndex() == 0 && queue->paths().value(0) == current && queue->count() == 6 && player->path() == current);
        queue->setShuffle(false);
        check(QStringLiteral("queue: shuffle off puts the order back"), queue->paths() == before);
        queue->setRepeat(QStringLiteral("all"));
        const bool all = player->mpvProperty(QStringLiteral("loop-playlist")).toString() == QLatin1String("inf");
        queue->setRepeat(QStringLiteral("one"));
        const bool one = player->mpvProperty(QStringLiteral("loop-file")).toString() == QLatin1String("inf");
        queue->setRepeat(QStringLiteral("off"));
        const QString offList = player->mpvProperty(QStringLiteral("loop-playlist")).toString(), offFile = player->mpvProperty(QStringLiteral("loop-file")).toString();
        const bool off = (offList == QLatin1String("no") || offList == QLatin1String("false")) && (offFile == QLatin1String("no") || offFile == QLatin1String("false"));
        check(QStringLiteral("queue: repeat all, one, off"), all && one && off, offList + u'/' + offFile);
        queue->clear();
        check(QStringLiteral("queue: clear"), queue->count() == 0);
    }

    // ---- the queue kept between runs -----------------------------------------------------------------
    {
        app->play(five, 2);
        waitLoaded(5000);
        player->seekTo(1.0);
        player->waitFor([&] { return player->position() >= 0.95; }, 3000);
        app->saveQueue();
        const double saved = player->position();
        QFile f(AudioApp::queuePath());
        f.open(QIODevice::ReadOnly);
        const QJsonObject state = QJsonDocument::fromJson(f.readAll()).object();
        check(QStringLiteral("queue saved"), state.value("paths").toArray().size() == 5 && state.value("index").toInt() == 2,
              QFileInfo(AudioApp::queuePath()).fileName());
        queue->clear();
        app->restoreQueue();
        const bool back = player->waitFor([&] { return player->loaded() && queue->count() == 5; }, 5000);
        check(QStringLiteral("queue put back, paused at its place"), back && queue->currentIndex() == 2 && player->paused() && near(player->position(), saved, 0.4),
              QStringLiteral("song %1 at %2 s (was %3 s)").arg(queue->currentIndex() + 1).arg(num(player->position())).arg(num(saved)));
    }

    // ---- ReplayGain: measured (sealed scanner, EBU R128), written, used ------------------------------
    {
        TagEditor ed;
        ed.setPaths({loud, quiet});
        bool ok = false;
        QString message;
        QEventLoop loop;
        QObject::connect(&ed, &TagEditor::loudnessDone, &loop, [&](bool done, const QString &m) {
            ok = done;
            message = m;
            loop.quit();
        });
        QTimer::singleShot(120000, &loop, &QEventLoop::quit);
        ed.evenLoudness();
        loop.exec();
        const QVariantMap l = TagEditor::read(loud), q = TagEditor::read(quiet);
        const double lg = l.value("rgTrackGain").toDouble(), qg = q.value("rgTrackGain").toDouble();
        check(QStringLiteral("loudness measured and written"), ok, message);
        check(QStringLiteral("track gains: 5× quieter is 14 dB more gain"), near(qg - lg, 13.98, 0.3) && near(lg, -11.3, 0.6),
              QStringLiteral("loud %1 dB, quiet %2 dB").arg(num(lg)).arg(num(qg)));
        check(QStringLiteral("album gain shared, peaks"), near(l.value("rgAlbumGain").toDouble(), q.value("rgAlbumGain").toDouble(), 0.001)
                                                            && near(l.value("rgTrackPeak").toDouble(), 0.5, 0.03) && near(q.value("rgTrackPeak").toDouble(), 0.1, 0.01),
              QStringLiteral("album %1 dB, peaks %2 and %3").arg(num(l.value("rgAlbumGain").toDouble())).arg(num(l.value("rgTrackPeak").toDouble(), 3))
                  .arg(num(q.value("rgTrackPeak").toDouble(), 3)));
        lib->waitForScans(60000);
        check(QStringLiteral("ReplayGain in the library"), near(lib->song(loud).rgTrackGain, lg, 0.01));
        app->play({loud});
        waitLoaded(5000);
        const QVariantMap track = player->mpvProperty(QStringLiteral("track-list")).toList().value(0).toMap();
        check(QStringLiteral("ReplayGain read by mpv"), near(track.value("replaygain-track-gain").toDouble(), lg, 0.05),
              num(track.value("replaygain-track-gain").toDouble()) + QStringLiteral(" dB"));
        player->setReplayGain(QStringLiteral("track"));
        player->setPreamp(3);
        const bool modes = player->mpvProperty(QStringLiteral("replaygain")).toString() == QLatin1String("track")
                           && near(player->mpvProperty(QStringLiteral("replaygain-preamp")).toDouble(), 3, 0.01);
        player->setReplayGain(QStringLiteral("off"));
        const QString offText = player->mpvProperty(QStringLiteral("replaygain")).toString();
        const bool offMode = offText == QLatin1String("no") || offText == QLatin1String("false");
        player->setReplayGain(QStringLiteral("album"));
        player->setPreamp(0);
        check(QStringLiteral("ReplayGain: off, by song, by album, preamp"), modes && offMode
                                                                              && player->mpvProperty(QStringLiteral("replaygain-clip")).toString() != QLatin1String("true"),
              QStringLiteral("%1, %2").arg(modes).arg(player->mpvProperty(QStringLiteral("replaygain")).toString()));
    }

    // ---- the equalizer ------------------------------------------------------------------------------
    {
        player->setEqPreset(QStringLiteral("Bass"));
        const QString filter = player->eqFilter();
        double peak = 0;
        QList<double> bass;
        for (const QVariant &v : player->eqBands()) bass << v.toDouble();
        for (int i = 0; i <= 96; ++i) peak = std::max(peak, Player::response(bass, 20 * std::pow(1000.0, i / 96.0)));
        check(QStringLiteral("EQ: Bass's filter"), filter.startsWith(QLatin1String("lavfi=[volume=-")) && filter.contains(QLatin1String("equalizer=f=31:t=o:w=1:g=6.0")),
              filter);
        check(QStringLiteral("EQ: room taken off so nothing clips"), filter.contains(QStringLiteral("volume=-%1dB").arg(peak, 0, 'f', 2)) && peak > 6,
              QStringLiteral("curve's top %1 dB").arg(num(peak)));
        check(QStringLiteral("EQ: mpv took it"), player->mpvProperty(QStringLiteral("af")).toList().size() == 1);
        app->play({flac});
        check(QStringLiteral("EQ: plays through it"), waitLoaded(5000) && player->error().isEmpty());
        check(QStringLiteral("EQ: Treble lifts the top"), Player::response({0, 0, 0, 0, 0, 0.5, 2, 3.5, 5, 6}, 16000) > 5);
        player->setEqBand(5, 4);
        check(QStringLiteral("EQ: a band moved makes Custom"), player->eqPreset() == QLatin1String("Custom") && player->eqBands().value(5).toDouble() == 4
                                                                   && player->presetBands(QStringLiteral("Custom")).value(0).toDouble() == 6);
        check(QStringLiteral("EQ: the curve for drawing"), player->eqCurve().size() == 64);
        player->setEqPreset(QStringLiteral("Flat"));
        check(QStringLiteral("EQ: Flat is no filter"), player->eqFilter().isEmpty() && player->mpvProperty(QStringLiteral("af")).toList().isEmpty());
    }

    // ---- speed and outputs ----------------------------------------------------------------------------
    {
        player->setSpeed(1.5);
        const bool speed = near(player->mpvProperty(QStringLiteral("speed")).toDouble(), 1.5, 0.001)
                           && player->mpvProperty(QStringLiteral("audio-pitch-correction")).toBool();
        player->setSpeed(5);
        check(QStringLiteral("speed 0.5–2×, the pitch kept"), speed && near(player->speed(), 2.0, 0.001));
        player->setSpeed(1);
        const QVariantList devices = player->devices();
        check(QStringLiteral("outputs: “same as the computer” first"), !devices.isEmpty() && devices.first().toMap().value("name") == QLatin1String("auto"),
              QStringLiteral("%1 outputs").arg(devices.size()));
        player->setDevice(QStringLiteral("pipewire/bluez_output.00_11_22_33_44_55.1"));
        check(QStringLiteral("outputs: one that isn't there falls back"), player->device().startsWith(QLatin1String("pipewire/bluez"))
                                                                         && player->mpvProperty(QStringLiteral("audio-device")).toString() == QLatin1String("auto"));
        player->setDevice(QStringLiteral("auto"));
    }

    // ---- the sleep timer --------------------------------------------------------------------------------
    {
        SleepTimer *sleep = app->sleep();
        sleep->setFadeSeconds(1.0);
        app->play({loud});
        waitLoaded(5000);
        player->setVolume(80);
        sleep->startSeconds(1.6);
        player->waitFor([&] { return sleep->fading() && sleep->remaining() < 0.5; }, 3000);
        const double faded = player->mpvProperty(QStringLiteral("volume")).toDouble();
        check(QStringLiteral("sleep: fades out"), faded < 60 && player->volume() == 80, QStringLiteral("mpv's volume %1").arg(num(faded, 1)));
        const bool slept = player->waitFor([&] { return !sleep->active() && player->paused(); }, 3000);
        player->waitFor([] { return false; }, 900);
        check(QStringLiteral("sleep: stops, and the volume comes back"), slept && near(player->mpvProperty(QStringLiteral("volume")).toDouble(), 80, 0.01));
        app->play({g1, g2});
        waitLoaded(5000);
        sleep->endOfSong();
        const bool end = player->waitFor([&] { return !sleep->active(); }, 5000);
        player->waitFor([] { return false; }, 300);
        check(QStringLiteral("sleep: at the end of the song"), end && player->paused() && queue->currentIndex() == 1 && player->position() < 0.6,
              QStringLiteral("song %1 at %2 s").arg(queue->currentIndex() + 1).arg(num(player->position())));
        sleep->setFadeSeconds(10);
    }

    // ---- MPRIS ------------------------------------------------------------------------------------------
    {
        app->play({flac, mp3});
        waitLoaded(5000);
        player->waitFor([&] { return !app->nowPlaying().isEmpty(); }, 2000);
        MprisPlayer *mp = app->mpris()->findChild<MprisPlayer *>();
        const QVariantMap md = mp ? mp->metadata() : QVariantMap();
        const QString art = md.value("mpris:artUrl").toString();
        check(QStringLiteral("MPRIS: metadata"), md.value("xesam:title").toString() == QLatin1String("FLAC sample")
                                                     && md.value("xesam:album").toString() == QLatin1String("Selftest Album")
                                                     && md.value("xesam:artist").toStringList() == QStringList{"Zirah Test Band"}
                                                     && md.value("mpris:length").toLongLong() > 1500000 && md.value("xesam:trackNumber").toInt() == 4,
              QStringLiteral("%1 · %2 µs").arg(md.value("xesam:title").toString()).arg(md.value("mpris:length").toLongLong()));
        check(QStringLiteral("MPRIS: the 512 px cover as a file"), art.startsWith(QLatin1String("file://")) && QImage(QUrl(art).toLocalFile()).width() == 512, art.right(30));
        check(QStringLiteral("MPRIS: playing"), mp && mp->playbackStatus() == QLatin1String("Playing") && mp->canGoNext());
        if (mp) {
            mp->setLoopStatus(QStringLiteral("Playlist"));
            mp->setShuffle(true);
            mp->setRate(1.25);
        }
        check(QStringLiteral("MPRIS: loop, shuffle and rate set"), queue->repeat() == QLatin1String("all") && queue->shuffle() && near(player->speed(), 1.25, 0.001));
        if (mp) {
            mp->setLoopStatus(QStringLiteral("None"));
            mp->setShuffle(false);
            mp->setRate(1);
        }
    }

    // ---- a file from elsewhere ----------------------------------------------------------------------
    {
        const int before = lib->songCount();
        app->openFiles({outside});
        const bool read = player->waitFor([&] { return app->nowPlaying().value("title").toString() == QLatin1String("Somewhere else"); }, 10000);
        check(QStringLiteral("opened file plays as the queue, read by the scanner"), read && queue->count() == 1 && queue->currentPath() == outside,
              app->nowPlaying().value("title").toString());
        check(QStringLiteral("opened file: library unchanged, “Add to library” offered"),
              lib->songCount() == before && app->nowPlaying().value("canAddToLibrary").toBool() && !app->nowPlaying().value("inLibrary").toBool()
                  && !app->nowPlaying().value("artUrl").toString().isEmpty());
        const QString added = app->addToLibrary(outside);
        lib->waitForScans(60000);
        check(QStringLiteral("add to library: copied into Music and read"), added == music + QStringLiteral("/Visitor/Away/elsewhere.mp3") && lib->contains(added), added);
    }

    // ---- Cast ---------------------------------------------------------------------------------------
    {
        const QString screens = QStringLiteral(
            R"([{"id":"a","kind":"googlecast","name":"Kitchen speaker","model":"Nest Audio","video":false,"group":false,"casting":false,"genuine":"yes"},)"
            R"({"id":"b","kind":"miracast","name":"Bedroom TV","video":true},)"
            R"({"id":"c","kind":"googlecast","name":"Living room","model":"Chromecast","video":true,"group":false,"genuine":"unknown"}])");
        const QVariantList devices = CastLink::soundDevices(screens);
        check(QStringLiteral("Cast: devices that play sound"), devices.size() == 2 && devices[0].toMap().value("speaker").toBool()
                                                                   && devices[1].toMap().value("name") == QLatin1String("Living room"));
        const QVariantMap s = CastLink::sessionIn(QStringLiteral(R"({"sessions":[{"id":"s1","phase":"playing","position":12.5}]})"), QStringLiteral("s1"));
        check(QStringLiteral("Cast: a session's status"), near(s.value("position").toDouble(), 12.5, 1e-9));
    }

    // ---- the folders watched ----------------------------------------------------------------------------
    {
        const int before = lib->songCount();
        const QString added = gaplessDir + QStringLiteral("/g4.flac");
        QFile::copy(g1, added);
        const bool seen = player->waitFor([&] { return lib->songCount() == before + 1; }, 20000);
        check(QStringLiteral("watch: a new file is read"), seen, QString::number(lib->songCount()));
        QFile::remove(added);
        const bool gone = player->waitFor([&] { return lib->songCount() == before; }, 20000);
        check(QStringLiteral("watch: a removed file is taken out"), gone, QString::number(lib->songCount()));
        // A quick rescan finds nothing to read
        lib->rescan();
        lib->waitForScans(30000);
        check(QStringLiteral("quick rescan: nothing changed, nothing read"), lib->scanTotal() == 0 && lib->songCount() == before,
              QStringLiteral("%1 read").arg(lib->scanTotal()));
    }

    app->queue()->clear();
    std::printf("\n%d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
}
