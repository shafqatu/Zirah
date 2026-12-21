#include "qrreader.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusObjectPath>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QImageReader>
#include <QStandardPaths>
#include <QUrl>
#include <QtConcurrent/QtConcurrentRun>

#include <ZXing/ReadBarcode.h>

#include <algorithm>

namespace {
const QString kPortal = QStringLiteral("org.freedesktop.portal.Desktop");
const QString kPortalPath = QStringLiteral("/org/freedesktop/portal/desktop");

QString localPath(const QString &pathOrUrl)
{
    if (pathOrUrl.startsWith(QLatin1String("file:"))) return QUrl(pathOrUrl).toLocalFile();
    return pathOrUrl;
}

// The portal's own pictures (Zirah's portal keeps them here for ten minutes):
// ours to remove once read. A picture anywhere else stays where it is.
bool portalPicture(const QString &path)
{
    const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    return !runtime.isEmpty() && QFileInfo(path).absolutePath() == QDir(runtime + QStringLiteral("/zirah-portal")).absolutePath();
}
}   // namespace

QrReader::QrReader(QObject *parent) : QObject(parent) {}

QrReader::~QrReader() { stopWaitingForPortal(); }

QString QrReader::decode(const QImage &image)
{
    if (image.isNull()) return {};
    QImage img = image.convertToFormat(QImage::Format_Grayscale8);
    // A phone photo or a big screen: ZXing finds codes faster in fewer pixels
    if (img.width() > 2400 || img.height() > 2400) img = img.scaled(2400, 2400, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    const ZXing::ImageView view(img.constBits(), img.width(), img.height(), ZXing::ImageFormat::Lum, int(img.bytesPerLine()));
    ZXing::ReaderOptions options;
    options.setFormats(ZXing::BarcodeFormat::QRCode);
    options.setTryHarder(true);
    options.setTryRotate(true);
    options.setTryInvert(true);            // light codes on dark pages
    options.setTextMode(ZXing::TextMode::Plain);
    const ZXing::Barcode code = ZXing::ReadBarcode(view, options);
    if (!code.isValid()) return {};
    return QString::fromStdString(code.text());
}

void QrReader::setBusy(bool b)
{
    if (b == m_busy) return;
    m_busy = b;
    emit busyChanged();
}

void QrReader::setError(const QString &e)
{
    if (e == m_error) return;
    m_error = e;
    emit errorChanged();
}

void QrReader::reset()
{
    setError({});
    m_foundFromCamera = false;
    if (m_framesRead) { m_framesRead = 0; emit framesReadChanged(); }
}

// ---- Camera ----------------------------------------------------------------------

void QrReader::setVideoSink(QVideoSink *sink)
{
    if (sink == m_sink) return;
    if (m_frameConn) disconnect(m_frameConn);
    m_sink = sink;
    if (sink) m_frameConn = connect(sink, &QVideoSink::videoFrameChanged, this, &QrReader::onFrame);
    m_foundFromCamera = false;
    emit videoSinkChanged();
}

void QrReader::onFrame(const QVideoFrame &frame)
{
    // Four or five looks a second are plenty, and one at a time
    if (m_foundFromCamera || !frame.isValid()) return;
    if (m_lastFrame.isValid() && m_lastFrame.elapsed() < 220) return;
    if (!m_decoding.testAndSetOrdered(0, 1)) return;
    m_lastFrame.start();
    const QImage image = frame.toImage();   // here: the conversion may need this thread's graphics
    auto *watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher] {
        const QString text = watcher->result();
        watcher->deleteLater();
        m_decoding.storeRelease(0);
        ++m_framesRead;
        emit framesReadChanged();
        if (text.isEmpty() || m_foundFromCamera || !m_sink) return;
        m_foundFromCamera = true;
        emit found(text, QStringLiteral("camera"));
    });
    watcher->setFuture(QtConcurrent::run([image] { return QrReader::decode(image); }));
}

// ---- A picture file ------------------------------------------------------------------

void QrReader::readFile(const QString &pathOrUrl)
{
    readImageFile(localPath(pathOrUrl), QStringLiteral("file"), false);
}

void QrReader::readImageFile(const QString &path, const QString &source, bool removeAfter)
{
    setError({});
    const QFileInfo info(path);
    if (!info.isFile() || info.size() > 40 * 1024 * 1024) {
        setError(tr("Couldn’t open %1.").arg(info.fileName()));
        if (removeAfter) QFile::remove(path);
        return;
    }
    setBusy(true);
    auto *watcher = new QFutureWatcher<QPair<QString, bool>>(this);
    connect(watcher, &QFutureWatcher<QPair<QString, bool>>::finished, this, [this, watcher, source, name = info.fileName()] {
        const auto [text, read] = watcher->result();
        watcher->deleteLater();
        setBusy(false);
        if (!read) setError(tr("%1 isn’t a picture Zirah can read.").arg(name));
        else if (text.isEmpty()) setError(source == QLatin1String("screen") ? tr("No QR code in that part of the screen. Draw the box round the whole code, with a little space.")
                                                                             : tr("No QR code found in %1.").arg(name));
        else emit found(text, source);
    });
    watcher->setFuture(QtConcurrent::run([path, removeAfter] {
        QImageReader reader(path);
        reader.setAutoTransform(true);      // a phone photo taken sideways
        const QImage image = reader.read();
        if (removeAfter) QFile::remove(path);
        if (image.isNull()) return qMakePair(QString(), false);
        return qMakePair(QrReader::decode(image), true);
    }));
}

// ---- Part of the screen: the portal's interactive screenshot ---------------------------

void QrReader::readScreenArea()
{
    if (!m_portalHandle.isEmpty()) return;     // already waiting for one
    setError({});
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) { setError(tr("The screen can’t be read here (no session bus).")); return; }
    // The request's path is known before the call, so its answer can't be missed
    const QString token = QStringLiteral("zirah_qr_%1_%2").arg(QCoreApplication::applicationPid()).arg(++m_tokens);
    const QString sender = bus.baseService().mid(1).replace(QLatin1Char('.'), QLatin1Char('_'));
    m_portalHandle = QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2").arg(sender, token);
    bus.connect(kPortal, m_portalHandle, QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Response"),
                this, SLOT(onPortalResponse(uint,QVariantMap)));
    setBusy(true);

    QDBusMessage m = QDBusMessage::createMethodCall(kPortal, kPortalPath, QStringLiteral("org.freedesktop.portal.Screenshot"), QStringLiteral("Screenshot"));
    m << QString() << QVariantMap{{QStringLiteral("handle_token"), token}, {QStringLiteral("interactive"), true}, {QStringLiteral("modal"), true}};
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(m, 10000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        QDBusPendingReply<QDBusObjectPath> r = *w;
        if (r.isError()) {
            stopWaitingForPortal();
            setBusy(false);
            setError(tr("The screen can’t be picked from here: %1").arg(r.error().message()));
            return;
        }
        // An older portal answers on a path of its own choosing
        const QString path = r.value().path();
        if (!m_portalHandle.isEmpty() && path != m_portalHandle) {
            stopWaitingForPortal();
            m_portalHandle = path;
            QDBusConnection::sessionBus().connect(kPortal, path, QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Response"),
                                                  this, SLOT(onPortalResponse(uint,QVariantMap)));
        }
    });
}

void QrReader::stopWaitingForPortal()
{
    if (m_portalHandle.isEmpty()) return;
    QDBusConnection::sessionBus().disconnect(kPortal, m_portalHandle, QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Response"),
                                             this, SLOT(onPortalResponse(uint,QVariantMap)));
    m_portalHandle.clear();
}

void QrReader::onPortalResponse(uint response, const QVariantMap &results)
{
    stopWaitingForPortal();
    setBusy(false);
    if (response == 1) return;                 // the person pressed Esc: nothing to say
    const QString path = QUrl(results.value(QStringLiteral("uri")).toString()).toLocalFile();
    if (response != 0 || path.isEmpty()) {
        setError(tr("The screen couldn’t be read. Try again, or save a picture of the code and open it."));
        return;
    }
    readImageFile(path, QStringLiteral("screen"), portalPicture(path));
}

// ---- Files to offer ---------------------------------------------------------------------

QVariantList QrReader::findFiles(const QStringList &endings) const
{
    struct Found { QString path, name, folder; QDateTime when; };
    QList<Found> all;
    const QList<QPair<QStandardPaths::StandardLocation, QString>> places = {
        {QStandardPaths::DownloadLocation, tr("Downloads")}, {QStandardPaths::DocumentsLocation, tr("Documents")},
        {QStandardPaths::DesktopLocation, tr("Desktop")}, {QStandardPaths::PicturesLocation, tr("Pictures")}};
    const QString home = QDir::homePath();
    QStringList seen;
    for (const auto &[where, label] : places) {
        const QString dir = QStandardPaths::writableLocation(where);
        if (dir.isEmpty() || dir == home || seen.contains(dir)) continue;   // an unset folder is the home folder
        seen << dir;
        const QFileInfoList files = QDir(dir).entryInfoList(QDir::Files | QDir::Readable, QDir::Time);
        for (const QFileInfo &fi : files) {
            const QString n = fi.fileName().toLower();
            if (!std::any_of(endings.begin(), endings.end(), [&](const QString &e) { return n.endsWith(e.toLower()); })) continue;
            all << Found{fi.absoluteFilePath(), fi.fileName(), label, fi.lastModified()};
        }
    }
    std::sort(all.begin(), all.end(), [](const Found &a, const Found &b) { return a.when > b.when; });
    QVariantList out;
    for (const Found &f : all.mid(0, 200))
        out << QVariantMap{{QStringLiteral("path"), f.path}, {QStringLiteral("name"), f.name}, {QStringLiteral("folder"), f.folder}};
    return out;
}
