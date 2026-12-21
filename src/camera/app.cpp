#include "app.h"
#include "askopener.h"
#include "codes.h"
#include "pw.h"

#include <ZXing/ReadBarcode.h>
#include <exiv2/exiv2.hpp>

#include <QClipboard>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImageReader>
#include <QImageWriter>
#include <QLocale>
#include <QMimeData>
#include <QPointer>
#include <QRandomGenerator>
#include <QStandardPaths>
#include <QThreadPool>
#include <QUrl>

#include <cstdio>

namespace Cam
{
namespace
{
const QString kCameraOff = QStringLiteral("/etc/modprobe.d/zirah-camera-off.conf");

QString sizeWords(qint64 bytes)
{
    if (bytes < 1000 * 1000) return QCoreApplication::translate("Cam", "%1 KB").arg(qMax<qint64>(1, bytes / 1000));
    return QCoreApplication::translate("Cam", "%1 MB").arg(QLocale().toString(bytes / 1e6, 'f', 1));
}

// A code found in a picture: its text, kind and corners (0..1)
struct Found
{
    QString text, format;
    QVariantList box;
};

Found findCode(const QImage &picture)
{
    Found f;
    if (picture.isNull()) return f;
    QImage gray = picture.convertToFormat(QImage::Format_Grayscale8);
    if (gray.width() > 1280) gray = gray.scaledToWidth(1280, Qt::SmoothTransformation);
    const ZXing::ImageView view(gray.constBits(), gray.width(), gray.height(), ZXing::ImageFormat::Lum, int(gray.bytesPerLine()));
    ZXing::ReaderOptions options;
    options.setTryHarder(true);
    options.setTryRotate(true);
    options.setTryInvert(true);
    options.setTextMode(ZXing::TextMode::Plain);
    for (const auto &r : ZXing::ReadBarcodes(view, options)) {
        if (!r.isValid()) continue;
        f.text = QString::fromStdString(r.text());
        f.format = QString::fromStdString(ZXing::ToString(r.format()));
        const auto &p = r.position();
        for (int i = 0; i < 4; ++i) f.box << double(p[i].x) / gray.width() << double(p[i].y) / gray.height();
        break;
    }
    return f;
}
}

CameraApp *CameraApp::instance()
{
    static CameraApp *one = new CameraApp;
    return one;
}

QStringList CameraApp::steps()
{
    return {QStringLiteral("Photo"), QStringLiteral("Timer"), QStringLiteral("Video"), QStringLiteral("Cameras"), QStringLiteral("Mirror"),
            QStringLiteral("Saved"), QStringLiteral("Camera off"), QStringLiteral("QR Wi-Fi"), QStringLiteral("QR Link"),
            QStringLiteral("QR Contact"), QStringLiteral("QR Text"), QStringLiteral("Take")};
}

CameraApp::CameraApp() : m_settings(QStringLiteral("Zirah"), QStringLiteral("camera"))
{
    m_camera = m_settings.value(QStringLiteral("camera")).toString();
    m_flipSet = m_settings.contains(QStringLiteral("flip"));
    m_flip = m_settings.value(QStringLiteral("flip"), true).toBool();
    m_grid = m_settings.value(QStringLiteral("grid"), false).toBool();
    m_timer = m_settings.value(QStringLiteral("timer"), 0).toInt();
    m_light = m_settings.value(QStringLiteral("light"), 0.6).toDouble();
    m_codec = m_settings.value(QStringLiteral("codec"), QStringLiteral("vp9")).toString();
    m_filmHeight = m_settings.value(QStringLiteral("filmHeight"), 1080).toInt();
    m_microphone = m_settings.value(QStringLiteral("microphone")).toString();
    m_sound = m_settings.value(QStringLiteral("sound"), true).toBool();
    for (int i = 0; i < 20; ++i) m_levels << 0.0;

    m_countdownTimer.setInterval(1000);
    connect(&m_countdownTimer, &QTimer::timeout, this, [this] {
        if (--m_countdown <= 0) {
            m_countdownTimer.stop();
            m_countdown = 0;
            emit countdownChanged();
            if (!m_takeFor.isEmpty()) takeAndHandOver();
            else takePhoto();
            return;
        }
        emit countdownChanged();
    });
    m_recTimer.setInterval(100);
    connect(&m_recTimer, &QTimer::timeout, this, [this] {
        m_levels.removeFirst();
        m_levels << double(m_paused ? 0.0f : Pw::instance()->level());
        emit recTick();
    });
    m_scanTimer.setInterval(300);
    connect(&m_scanTimer, &QTimer::timeout, this, &CameraApp::scanForCodes);
    // A camera that says nothing for a while: probably waiting for an answer
    m_startTimer.setSingleShot(true);
    m_startTimer.setInterval(4000);
    connect(&m_startTimer, &QTimer::timeout, this, [this] {
        if (m_state == QLatin1String("starting"))
            setState(QStringLiteral("starting"), tr("Waiting for the camera… If Zirah asked whether Zirah Camera may use it, answer in the top right."));
    });
    connect(&m_filmer, &QObject::destroyed, this, [] {});
}

void CameraApp::startCamera()
{
    Pw *pw = Pw::instance();
    // (once: startCamera runs once per start)
    connect(pw, &Pw::devicesChanged, this, &CameraApp::devicesChanged, Qt::UniqueConnection);
    connect(pw, &Pw::flowingChanged, this, [this, pw] {
        if (pw->flowing()) {
            m_startTimer.stop();
            setState(QStringLiteral("live"));
        }
    });
    connect(pw, &Pw::frameArrived, this, [this] {
        if (m_state != QLatin1String("live") && Pw::instance()->flowing()) setState(QStringLiteral("live"));
    });
    connect(pw, &Pw::streamError, this, [this](const QString &why) {
        if (recording()) stopFilming();
        setState(QStringLiteral("error"), why);
    });
    if (QFileInfo::exists(kCameraOff)) {
        setState(QStringLiteral("off"));
        return;
    }
    if (!pw->connect()) {
        setState(QStringLiteral("nopipewire"), tr("PipeWire isn't running, so no camera can be reached. Signing out and in again starts it."));
        return;
    }
    setState(QStringLiteral("starting"));
    // The registry fills in a moment
    QTimer::singleShot(1500, this, [this] {
        if (m_cameras.isEmpty() && m_state == QLatin1String("starting")) setState(QStringLiteral("none"));
    });
}

void CameraApp::setState(const QString &state, const QString &text)
{
    if (state == m_state && text == m_stateText) return;
    m_state = state;
    m_stateText = text;
    emit stateChanged();
}

void CameraApp::devicesChanged()
{
    QVariantList list;
    QString first;
    const QDateTime now = QDateTime::currentDateTime();
    for (const CameraInfo &c : Pw::instance()->cameras()) {
        QString sub = c.infrared ? tr("For face sign-in on Windows. Zirah doesn't use it.")
                      : c.place == QLatin1String("front") ? tr("Above the screen, facing you")
                      : c.place == QLatin1String("back") ? tr("On the back")
                      : c.place == QLatin1String("usb") ? tr("Plugged in")
                                                        : (c.api == QLatin1String("libcamera") ? tr("A built-in camera (libcamera)") : tr("A camera"));
        list << QVariantMap{{"name", c.name}, {"label", c.label}, {"place", c.place}, {"api", c.api}, {"infrared", c.infrared}, {"sub", sub}, {"path", c.path}};
        if (first.isEmpty() && !c.infrared) first = c.name;
    }
    Q_UNUSED(now)
    const bool changed = list != m_cameras;
    m_cameras = list;
    bool present = false;
    for (const QVariant &v : std::as_const(m_cameras))
        if (v.toMap().value("name").toString() == m_camera && !v.toMap().value("infrared").toBool()) present = true;
    if (!present) {
        if (recording()) stopFilming();
        m_camera = first;
    }
    if (changed || !present) emit camerasChanged();
    if (!m_demo.isEmpty()) return;
    if (m_camera.isEmpty()) {
        Pw::instance()->watch(QString());
        if (m_state != QLatin1String("off") && m_state != QLatin1String("nopipewire")) setState(QStringLiteral("none"));
        return;
    }
    if (Pw::instance()->watching() != m_camera) {
        // The front camera (and one we can't place) as in a mirror; a back camera as it is
        if (!m_flipSet) {
            m_flip = current().value("place").toString() != QLatin1String("back");
            emit settingsChanged();
        }
        setState(QStringLiteral("starting"));
        m_startTimer.start();
        Pw::instance()->watch(m_camera);
    }
}

void CameraApp::setMode(const QString &mode)
{
    if (mode == m_mode) return;
    if (recording()) stopFilming();
    cancelTimer();
    m_mode = mode;
    dismissCode();
    if (m_demo.isEmpty()) {
        if (mode == QLatin1String("qr")) m_scanTimer.start();
        else m_scanTimer.stop();
    }
    emit modeChanged();
}

void CameraApp::tryAgain()
{
    if (!m_demo.isEmpty() || m_camera.isEmpty()) return;
    setState(QStringLiteral("starting"));
    m_startTimer.start();
    Pw::instance()->watch(QString());
    Pw::instance()->watch(m_camera);
}

void CameraApp::setCamera(const QString &name)
{
    if (name == m_camera) return;
    for (const QVariant &v : std::as_const(m_cameras)) {
        const QVariantMap c = v.toMap();
        if (c.value("name").toString() != name || c.value("infrared").toBool()) continue;
        if (recording()) stopFilming();
        m_camera = name;
        m_settings.setValue(QStringLiteral("camera"), name);
        emit camerasChanged();
        if (m_demo.isEmpty()) {
            setState(QStringLiteral("starting"));
            m_startTimer.start();
            Pw::instance()->watch(name);
        }
        return;
    }
}

QVariantMap CameraApp::current() const
{
    for (const QVariant &v : m_cameras)
        if (v.toMap().value("name").toString() == m_camera) return v.toMap();
    return {};
}

QString CameraApp::cameraLabel() const
{
    const QString l = current().value("label").toString();
    return l.isEmpty() ? tr("Camera") : l;
}

QString CameraApp::sizeText() const
{
    if (!m_demo.isEmpty()) return QStringLiteral("1080p");
    const QSize s = Pw::instance()->frameSize();
    if (!s.isValid() || s.isEmpty()) return QString();
    return s.height() >= 2160 ? QStringLiteral("4K") : QStringLiteral("%1p").arg(s.height());
}

void CameraApp::setFlip(bool on)
{
    m_flipSet = true;
    if (on == m_flip) return;
    m_flip = on;
    m_settings.setValue(QStringLiteral("flip"), on);
    emit settingsChanged();
}
void CameraApp::setGrid(bool on)
{
    if (on == m_grid) return;
    m_grid = on;
    m_settings.setValue(QStringLiteral("grid"), on);
    emit settingsChanged();
}
void CameraApp::setTimer(int s)
{
    s = s >= 10 ? 10 : s >= 3 ? 3 : 0;
    if (s == m_timer) return;
    m_timer = s;
    m_settings.setValue(QStringLiteral("timer"), s);
    emit settingsChanged();
}
void CameraApp::setLight(double v)
{
    v = qBound(0.0, v, 1.0);
    if (qFuzzyCompare(v, m_light)) return;
    m_light = v;
    m_settings.setValue(QStringLiteral("light"), v);
    emit settingsChanged();
}
void CameraApp::setCodec(const QString &c)
{
    if (c == m_codec || !codecs().contains(c)) return;
    m_codec = c;
    m_settings.setValue(QStringLiteral("codec"), c);
    emit settingsChanged();
}
void CameraApp::setFilmHeight(int h)
{
    h = h >= 1080 ? 1080 : h >= 720 ? 720 : 480;
    if (h == m_filmHeight) return;
    m_filmHeight = h;
    m_settings.setValue(QStringLiteral("filmHeight"), h);
    emit settingsChanged();
}
void CameraApp::setMicrophone(const QString &m)
{
    if (m == m_microphone) return;
    m_microphone = m;
    m_settings.setValue(QStringLiteral("microphone"), m);
    emit settingsChanged();
}
void CameraApp::setSound(bool on)
{
    if (on == m_sound) return;
    m_sound = on;
    m_settings.setValue(QStringLiteral("sound"), on);
    emit settingsChanged();
}

QStringList CameraApp::codecs() const
{
    static const QStringList c = m_demo.isEmpty() ? Filmer::codecs() : QStringList{QStringLiteral("vp9"), QStringLiteral("av1")};
    return c;
}

QVariantList CameraApp::microphones() const
{
    if (!m_demo.isEmpty()) return {QVariantMap{{"name", ""}, {"label", tr("Built-in microphone")}}};
    return Pw::instance()->microphones();
}

QString CameraApp::photoText() const
{
    QSize s = m_demo.isEmpty() ? Pw::instance()->frameSize() : QSize(1920, 1080);
    if (!s.isValid() || s.isEmpty()) return tr("JPEG");
    return tr("JPEG · %1 × %2").arg(s.width()).arg(s.height());
}

QString CameraApp::filmText() const
{
    return tr("%1 · %2p · 30 a second").arg(m_codec == QLatin1String("av1") ? tr("WebM AV1") : tr("WebM")).arg(m_filmHeight);
}

QString CameraApp::soundText() const
{
    if (!m_sound) return tr("No sound");
    for (const QVariant &v : microphones())
        if (v.toMap().value("name").toString() == m_microphone && !m_microphone.isEmpty()) return v.toMap().value("label").toString();
    return m_demo.isEmpty() ? tr("The usual microphone") : tr("Built-in microphone");
}

QString CameraApp::recTime() const
{
    const int s = m_demoRec ? 42 : int(m_filmer.seconds());
    return QStringLiteral("%1:%2").arg(s / 60, 2, 10, QLatin1Char('0')).arg(s % 60, 2, 10, QLatin1Char('0'));
}

QString CameraApp::recSize() const
{
    return m_demoRec ? QStringLiteral("18.6 MB") : sizeWords(m_filmer.bytes());
}

QImage CameraApp::pictureNow() const
{
    if (!m_demo.isEmpty()) return QImage(m_demo.value("scene").toString());
    return Pw::instance()->latest();
}

// ---- photos ---------------------------------------------------------------------

void CameraApp::shutter()
{
    if (m_mode == QLatin1String("video")) {
        if (recording()) stopFilming();
        else startFilming();
        return;
    }
    if (m_mode != QLatin1String("photo")) return;
    if (m_countdownTimer.isActive()) {   // "Press again to stop it"
        cancelTimer();
        return;
    }
    if (m_timer > 0) {
        m_countdown = m_timer;
        emit countdownChanged();
        m_countdownTimer.start();
        return;
    }
    takePhoto();
}

void CameraApp::cancelTimer()
{
    if (!m_countdownTimer.isActive() && m_countdown == 0) return;
    m_countdownTimer.stop();
    m_countdown = 0;
    emit countdownChanged();
}

bool CameraApp::savePhoto(const QImage &picture, const QString &path, QString *error)
{
    QImageWriter w(path, "jpeg");
    w.setQuality(92);
    w.setOptimizedWrite(true);
    w.setProgressiveScanWrite(true);
    if (!w.write(picture)) {
        if (error) *error = tr("The photo couldn't be saved (%1).").arg(w.errorString());
        return false;
    }
    // The camera's name and the time; never a location
    try {
        auto image = Exiv2::ImageFactory::open(path.toStdString());
        image->readMetadata();
        Exiv2::ExifData &exif = image->exifData();
        const std::string when = QDateTime::currentDateTime().toString(QStringLiteral("yyyy:MM:dd HH:mm:ss")).toStdString();
        exif["Exif.Image.Model"] = cameraLabel().toStdString();
        exif["Exif.Image.Software"] = std::string("Zirah Camera");
        exif["Exif.Image.DateTime"] = when;
        exif["Exif.Photo.DateTimeOriginal"] = when;
        exif["Exif.Photo.DateTimeDigitized"] = when;
        exif["Exif.Image.Orientation"] = uint16_t(1);
        image->writeMetadata();
    } catch (const std::exception &) {
        // The photo is there; only its details are missing
    }
    return true;
}

void CameraApp::takePhoto()
{
    const QImage picture = pictureNow();
    if (picture.isNull()) {
        emit message(tr("There's no picture from the camera yet."));
        return;
    }
    emit flashed();
    if (!m_demo.isEmpty()) return;
    const QString path = newShotPath(false);
    QString error;
    if (!savePhoto(picture, path, &error)) {
        emit message(error);
        return;
    }
    m_shots.refresh();
    emit saved({{"path", path}, {"name", QFileInfo(path).fileName()}, {"size", sizeWords(QFileInfo(path).size())}, {"video", false},
                {"url", QStringLiteral("image://shots/") + QString::fromLatin1(QUrl::toPercentEncoding(path))}});
}

// ---- films ----------------------------------------------------------------------

void CameraApp::startFilming()
{
    if (!m_demo.isEmpty()) return;
    if (m_state != QLatin1String("live")) {
        emit message(tr("There's no picture from the camera yet."));
        return;
    }
    FilmSettings s;
    s.path = newShotPath(true);
    s.codec = m_codec;
    s.maxHeight = m_filmHeight;
    s.sound = m_sound;
    QString error;
    if (!m_filmer.start(s, &error)) {
        emit message(error);
        return;
    }
    m_filmPath = s.path;
    m_paused = false;
    Filmer *f = &m_filmer;
    Pw::instance()->setFrameSink([f](const QImage &picture, qint64 usec) { f->addPicture(picture, usec); });
    if (m_sound && !Pw::instance()->soundOn(m_microphone, [f](const float *x, int n) { f->addSound(x, n); }))
        emit message(tr("No microphone answered, so this film has no sound."));
    m_recTimer.start();
    emit recordingChanged();
}

void CameraApp::stopFilming()
{
    if (!m_filmer.running()) return;
    Pw::instance()->setFrameSink(nullptr);
    Pw::instance()->soundOff();
    m_recTimer.stop();
    QString error;
    const QImage poster = m_filmer.poster();
    const double secs = m_filmer.stop(&error);
    m_paused = false;
    for (QVariant &v : m_levels) v = 0.0;
    emit recordingChanged();
    emit recTick();
    if (secs <= 0) {
        emit message(error.isEmpty() ? tr("The film couldn't be saved.") : error);
        return;
    }
    if (!poster.isNull()) {
        QDir().mkpath(postersFolder());
        poster.scaled(640, 360, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation)
            .save(postersFolder() + u'/' + QFileInfo(m_filmPath).completeBaseName() + QStringLiteral(".jpg"), "JPEG", 85);
    }
    m_shots.refresh();
    emit saved({{"path", m_filmPath}, {"name", QFileInfo(m_filmPath).fileName()}, {"size", sizeWords(QFileInfo(m_filmPath).size())}, {"video", true},
                {"url", QStringLiteral("image://shots/") + QString::fromLatin1(QUrl::toPercentEncoding(m_filmPath))}});
}

void CameraApp::togglePause()
{
    if (!m_filmer.running()) return;
    m_paused = !m_paused;
    m_filmer.setPaused(m_paused);
    emit recordingChanged();
}

// ---- codes ----------------------------------------------------------------------

void CameraApp::scanForCodes()
{
    if (m_scanning || !m_code.isEmpty() || m_mode != QLatin1String("qr")) return;
    const QImage picture = Pw::instance()->latest();
    if (picture.isNull()) return;
    m_scanning = true;
    QPointer<CameraApp> self(this);
    QThreadPool::globalInstance()->start([self, picture] {
        const Found f = findCode(picture);
        QMetaObject::invokeMethod(qApp, [self, f] {
            if (!self) return;
            self->m_scanning = false;
            if (f.text.isEmpty() || !self->m_code.isEmpty() || self->m_mode != QLatin1String("qr")) return;
            self->m_code = Codes::describe(f.text, f.format);
            self->m_codeBox = f.box;
            emit self->codeChanged();
        }, Qt::QueuedConnection);
    });
}

void CameraApp::dismissCode()
{
    if (m_code.isEmpty() && m_codeBox.isEmpty()) return;
    m_code.clear();
    m_codeBox.clear();
    emit codeChanged();
}

void CameraApp::readPicture(const QString &pathOrUrl)
{
    const QString path = pathOrUrl.startsWith(QLatin1String("file:")) ? QUrl(pathOrUrl).toLocalFile() : pathOrUrl;
    QImageReader r(path);
    r.setAutoTransform(true);
    const QImage img = r.read();
    if (img.isNull()) {
        emit message(tr("That isn't a picture Zirah Camera can read."));
        return;
    }
    const Found f = findCode(img);
    if (f.text.isEmpty()) {
        emit message(tr("No code was found in “%1”.").arg(QFileInfo(path).fileName()));
        return;
    }
    if (m_mode != QLatin1String("qr")) setMode(QStringLiteral("qr"));
    m_code = Codes::describe(f.text, f.format);
    m_codeBox.clear();
    emit codeChanged();
}

QString CameraApp::codeAction(const QString &action)
{
    const QString kind = m_code.value("kind").toString();
    QString why;
    if (action == QLatin1String("copy") || action == QLatin1String("copyAddress")) {
        const QString text = action == QLatin1String("copyAddress") ? m_code.value("full").toString()
                             : kind == QLatin1String("contact") ? m_code.value("vcard").toString()
                             : m_code.value("copy", m_code.value("raw")).toString();
        auto *mime = new QMimeData;
        mime->setText(text);
        // Sign-in secrets stay out of clipboard history (the shell's Super+V honours this mark)
        if (m_code.value("private").toBool()) mime->setData(QStringLiteral("x-kde-passwordManagerHint"), "secret");
        QGuiApplication::clipboard()->setMimeData(mime);
        emit message(m_code.value("private").toBool() ? tr("Copied. It's left out of clipboard history.") : tr("Copied."));
        return {};
    }
    if (action == QLatin1String("join") && kind == QLatin1String("wifi")) why = zirah::askOpener({QStringLiteral("wifi"), m_code.value("raw").toString()});
    else if (action == QLatin1String("open") && kind == QLatin1String("url")) why = zirah::askOpener({QStringLiteral("url"), m_code.value("full").toString()});
    else if (action == QLatin1String("contact") && kind == QLatin1String("contact")) why = zirah::askOpener({QStringLiteral("contact"), m_code.value("vcard").toString()});
    else if (action == QLatin1String("event") && kind == QLatin1String("event")) why = zirah::askOpener({QStringLiteral("event"), m_code.value("ics").toString()});
    else if (action == QLatin1String("mail") && kind == QLatin1String("email")) why = zirah::askOpener({QStringLiteral("url"), m_code.value("mailto").toString()});
    else if (action == QLatin1String("map") && kind == QLatin1String("place")) why = zirah::askOpener({QStringLiteral("url"), m_code.value("map").toString()});
    else return tr("That can't be done with this code.");
    if (why.isEmpty() && action != QLatin1String("join")) dismissCode();
    if (!why.isEmpty()) emit message(why);
    return why;
}

// ---- places ---------------------------------------------------------------------

QString CameraApp::openShot(const QString &path)
{
    const QString why = zirah::askOpener({QStringLiteral("file"), path});
    if (!why.isEmpty()) emit message(why);
    return why;
}

QString CameraApp::showShot(const QString &path)
{
    const QString why = zirah::askOpener({QStringLiteral("folder"), QFileInfo(path).absolutePath(), QFileInfo(path).fileName()});
    if (!why.isEmpty()) emit message(why);
    return why;
}

QString CameraApp::openPrivacy()
{
    const QString why = zirah::askOpener({QStringLiteral("privacy")});
    if (!why.isEmpty()) emit message(why);
    return why;
}

// ---- Contacts' Take one ----------------------------------------------------------

void CameraApp::takeAndHandOver()
{
    const QImage picture = pictureNow();
    if (picture.isNull()) {
        emit message(tr("There's no picture from the camera yet."));
        return;
    }
    emit flashed();
    // Into this app's own folder in the runtime folder; Contacts reads it from outside the walls
    // (/run/user/<uid>/zirah-apps/camera when sealed), then removes it
    const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR", QDir::tempPath());
    const QString name = QStringLiteral("take-%1.jpg").arg(QRandomGenerator::system()->generate64(), 16, 16, QLatin1Char('0'));
    QString error;
    if (!savePhoto(picture, runtime + u'/' + name, &error)) {
        emit message(error);
        return;
    }
    QFile::setPermissions(runtime + u'/' + name, QFile::ReadOwner | QFile::WriteOwner);
    const QString outside = qEnvironmentVariableIsSet("ZIRAH_SEALED")
                                ? QStringLiteral("/run/user/%1/zirah-apps/camera/%2").arg(::getuid()).arg(name)
                                : runtime + u'/' + name;
    std::printf("%s\n", outside.toLocal8Bit().constData());
    std::fflush(stdout);
    QTimer::singleShot(150, qApp, [] { QCoreApplication::exit(0); });
}

void CameraApp::cancelTake()
{
    QCoreApplication::exit(1);
}

// ---- --screenshot ------------------------------------------------------------------

void CameraApp::setDemo(const QVariantMap &demoIn)
{
    QVariantMap demo = demoIn;
    const QString step = demo.value("step").toString();
    const QString scenes = qEnvironmentVariable("ZIRAH_CAMERA_SCENES");
    auto scene = [&](const QString &n) { return scenes + u'/' + n + QStringLiteral(".png"); };
    demo.insert("scene", scene(step.startsWith(QLatin1String("QR")) ? QStringLiteral("alex-qr") : step == QLatin1String("Take") ? QStringLiteral("sam") : QStringLiteral("alex")));
    m_demo = demo;
    m_cameras = {QVariantMap{{"name", "builtin"}, {"label", tr("Built-in camera")}, {"place", "front"}, {"sub", tr("Above the screen, facing you")},
                             {"tags", QStringList{QStringLiteral("1080p"), tr("Photos 2 MP")}}, {"scene", scene(QStringLiteral("alex"))}},
                 QVariantMap{{"name", "usb"}, {"label", tr("USB camera")}, {"place", "usb"}, {"sub", tr("Plugged in at 10:12 · on the monitor")},
                             {"tags", QStringList{QStringLiteral("4K"), tr("Its own microphone")}}, {"scene", scene(QStringLiteral("kim-wide"))}},
                 QVariantMap{{"name", "ir"}, {"label", tr("Infrared camera")}, {"place", ""}, {"infrared", true},
                             {"sub", tr("For face sign-in on Windows. Zirah doesn't use it.")}, {"tags", QStringList{tr("Not used")}}}};
    m_camera = QStringLiteral("builtin");
    m_flip = true;
    m_grid = false;
    m_timer = step == QLatin1String("Timer") ? 3 : 0;
    m_codec = QStringLiteral("vp9");
    m_filmHeight = 1080;
    m_sound = true;
    m_mode = step == QLatin1String("Video") ? QStringLiteral("video") : step == QLatin1String("Mirror") ? QStringLiteral("mirror")
             : step.startsWith(QLatin1String("QR")) ? QStringLiteral("qr") : QStringLiteral("photo");
    m_state = step == QLatin1String("Camera off") ? QStringLiteral("off") : QStringLiteral("live");
    if (step == QLatin1String("Timer")) m_countdown = 3;
    if (step == QLatin1String("Video")) {
        m_demoRec = true;
        m_levels.clear();
        for (double v : {0.2, 0.35, 0.6, 0.45, 0.8, 0.5, 0.3, 0.65, 0.9, 0.55, 0.4, 0.7, 0.5, 0.3, 0.6, 0.85, 0.45, 0.25, 0.5, 0.35}) m_levels << v;
    }
    if (step == QLatin1String("QR Wi-Fi")) m_code = Codes::describe(QStringLiteral("WIFI:S:Cafe Example;T:WPA;P:made-up-password;;"));
    if (step == QLatin1String("QR Link")) m_code = Codes::describe(QStringLiteral("https://menu.example.com/table/12?lang=en"));
    if (step == QLatin1String("QR Contact"))
        m_code = Codes::describe(QStringLiteral("BEGIN:VCARD\nVERSION:3.0\nFN:Sam Lee\nN:Lee;Sam;;;\nORG:Northwind\nTITLE:Design lead\nTEL:+1 555 0142\nEMAIL:sam.lee@example.com\nURL:northwind.example\nEND:VCARD"));
    if (step == QLatin1String("QR Text")) m_code = Codes::describe(QStringLiteral("Locker 14 · code 4471 · back by 18:00"));
    if (!m_code.isEmpty()) m_codeBox = {0.566, 0.265, 0.79, 0.24, 0.81, 0.69, 0.585, 0.715};
    // Today's shots: the drawn scenes
    QVariantList today;
    const QList<QPair<QString, QString>> shots{{"alex", ""}, {"kim", ""}, {"face", "0:42"}, {"plant", ""}, {"sam", ""}, {"kim-wide", ""}};
    int i = 0;
    for (const auto &[n, len] : shots)
        today << QVariantMap{{"path", scene(n)}, {"url", QStringLiteral("image://shots/") + QString::fromLatin1(QUrl::toPercentEncoding(scene(n)))},
                             {"video", !len.isEmpty()}, {"length", len}, {"time", QStringLiteral("10:%1").arg(21 - i++, 2, 10, QLatin1Char('0'))}};
    if (step == QLatin1String("Saved"))
        today.prepend(QVariantMap{{"path", scene("alex")}, {"url", QStringLiteral("image://shots/") + QString::fromLatin1(QUrl::toPercentEncoding(scene("alex")))},
                                  {"video", false}, {"length", ""}, {"time", "10:24"}, {"fresh", true}});
    QVariantMap last = today.first().toMap();
    last.insert("when", step == QLatin1String("Saved") ? tr("Just now") : step == QLatin1String("Camera off") ? tr("Yesterday") : QStringLiteral("10:21"));
    m_shots.setDemo(today, last);
    if (step == QLatin1String("Take")) m_takeFor = tr("Sam Lee");
}
}
