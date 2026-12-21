// zirah-recorder-test: the recorder's pipeline without a screen (not
// installed). Records a moving test picture and test tones through the real
// Recorder (frame thread, sound thread, encoder, ffmpeg, remux), and runs
// the trim window's exports, so the files can be checked with ffprobe.
//
//   zirah-recorder-test record [--format mp4|webm] [--fps 30|60] [--size WxH]
//                               [--seconds N] [--pause] [--toggle-mic] [--folder DIR]
//   zirah-recorder-test export FILE [--start S] [--end E] [--format mp4|webm|gif]
//                               [--quality smaller|balanced|best] [--mic 0|1] [--app 0|1] [--copy]
//   zirah-recorder-test thumbs FILE
//
// Run with QT_QPA_PLATFORM=offscreen; ZIRAH_RECORDER_TEST=1 is set here.
#include "recorder.h"
#include "trimsession.h"

#include <QElapsedTimer>
#include <QGuiApplication>
#include <QTimer>
#include <cstdio>

static QString arg(const QStringList &a, const QString &name, const QString &fallback = {})
{
    const int i = a.indexOf(name);
    return i >= 0 && i + 1 < a.size() ? a[i + 1] : fallback;
}

int main(int argc, char **argv)
{
    if (!qEnvironmentVariableIsSet("ZIRAH_RECORDER_TEST")) qputenv("ZIRAH_RECORDER_TEST", "1");
    QGuiApplication app(argc, argv);
    const QStringList a = app.arguments();
    const QString mode = a.value(1);

    if (mode == "record") {
        if (a.contains("--folder")) qputenv("ZIRAH_RECORDER_FOLDER", arg(a, "--folder").toUtf8());
        const QStringList size = arg(a, "--size", "1280x720").split('x');
        const double seconds = arg(a, "--seconds", "5").toDouble();
        Recorder *r = Recorder::instance();
        QElapsedTimer wall;
        QObject::connect(r, &Recorder::started, [&] {
            wall.start();
            printf("started: %dx%d, %d fps, %s\n", r->frameSize().width(), r->frameSize().height(), r->fps(), qPrintable(r->format()));
            if (a.contains("--pause")) {
                QTimer::singleShot(1500, [r] { printf("pause at %.2f s\n", r->elapsed()); r->pause(); });
                QTimer::singleShot(2500, [r] { r->resume(); printf("resume\n"); });
            }
            if (a.contains("--toggle-mic")) {
                QTimer::singleShot(1000, [r] { r->setMicrophone(false); printf("mic off\n"); });
                QTimer::singleShot(2000, [r] { r->setMicrophone(true); printf("mic on\n"); });
            }
            QTimer::singleShot(int(seconds * 1000) + (a.contains("--pause") ? 1000 : 0), [r, &wall] {
                printf("stop: %.2f s recorded (%.2f s wall), %d frames dropped\n", r->elapsed(), wall.elapsed() / 1000.0, r->droppedFrames());
                r->stop();
            });
        });
        QObject::connect(r, &Recorder::finished, [&](const QString &path) {
            printf("finished: %s\n", qPrintable(path));
            const QVariantMap info = Recorder::soundInfo(path);
            printf("sound: mic=%d app=%d stems=%s\n", info["mic"].toBool(), info["app"].toBool(), qPrintable(info["stems"].toString()));
            app.quit();
        });
        QObject::connect(r, &Recorder::failed, [&](const QString &m) {
            printf("failed: %s\n", qPrintable(m));
            if (!r->recording() && !r->finishing()) app.exit(1);
        });
        QObject::connect(r, &Recorder::soundChanged, [r] { if (!r->soundProblem().isEmpty()) printf("sound: %s (mic %d, apps %d)\n", qPrintable(r->soundProblem()), r->microphone(), r->appSound()); });
        if (a.contains("--quit"))   // the app quitting mid-recording
            QObject::connect(r, &Recorder::started, [&app] { QTimer::singleShot(2000, [&app] { printf("quitting\n"); app.quit(); }); });
        if (a.contains("--kill-ffmpeg"))
            QObject::connect(r, &Recorder::started, [] { QTimer::singleShot(2000, [] { printf("killing ffmpeg\n"); system("pkill -f 'ffmpeg.*pipe:0'"); }); });
        QObject::connect(r, &Recorder::micLevelChanged, [r] { static int n = 0; if (++n % 10 == 0) printf("mic level %.2f\n", r->micLevel()); });
        QVariantMap what{{"kind", "area"},
                         {"rect", QVariantMap{{"x", 0}, {"y", 0}, {"w", size.value(0).toInt()}, {"h", size.value(1).toInt()}}},
                         {"format", arg(a, "--format", "mp4")}, {"fps", arg(a, "--fps", "30").toInt()},
                         {"microphone", true}, {"appSound", true}};
        r->start(what);
        return app.exec();
    }

    if (mode == "export" || mode == "thumbs") {
        TrimSession s;
        QObject::connect(&s, &TrimSession::infoChanged, [&] {
            if (!s.problem().isEmpty()) { printf("problem: %s\n", qPrintable(s.problem())); app.exit(1); return; }
            if (!s.ready()) return;
            printf("ready: %s, %.2f s, %dx%d, %.2f fps, %s, audio=%d separate=%d mic=%d app=%d\n", qPrintable(s.title()), s.duration(),
                   s.videoSize().width(), s.videoSize().height(), s.fps(), qPrintable(s.sizeText(s.fileSize())), s.hasAudio(),
                   s.separate(), s.micRecorded(), s.appRecorded());
            if (mode == "thumbs") return;
            QVariantMap o{{"start", arg(a, "--start", "0").toDouble()}, {"end", arg(a, "--end", QString::number(s.duration())).toDouble()},
                          {"format", arg(a, "--format", "mp4")}, {"quality", arg(a, "--quality", "balanced")},
                          {"mic", arg(a, "--mic", "1") == "1"}, {"app", arg(a, "--app", "1") == "1"}};
            printf("unchanged=%d, estimate %s\n", s.unchanged(o), qPrintable(s.sizeText(s.estimate(o))));
            if (a.contains("--copy")) s.copy(o);
            else s.save(o);
        });
        QObject::connect(&s, &TrimSession::thumbnailsChanged, [&] {
            if (mode != "thumbs" || s.thumbnails().isEmpty() || s.thumbnails().contains(QString())) return;
            for (const QString &t : s.thumbnails()) printf("thumb %s\n", qPrintable(t));
            app.quit();
        });
        QObject::connect(&s, &TrimSession::progressChanged, [&] { static int last = -1; const int p = int(s.progress() * 4); if (p != last) { last = p; printf("progress %.0f%%\n", s.progress() * 100); } });
        QObject::connect(&s, &TrimSession::saved, [&](const QString &p) { printf("saved: %s\n", qPrintable(p)); app.quit(); });
        QObject::connect(&s, &TrimSession::copied, [&](const QString &p) { printf("copied: %s\n", qPrintable(p)); app.quit(); });
        QObject::connect(&s, &TrimSession::failed, [&](const QString &m) { printf("failed: %s\n", qPrintable(m)); app.exit(1); });
        s.setSource(a.value(2));
        return app.exec();
    }

    fprintf(stderr, "usage: zirah-recorder-test record|export FILE|thumbs FILE [options]\n");
    return 2;
}
