#include "contactsapp.h"
#include <unistd.h>
#include <QFile>

#include <QBuffer>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QPainter>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>

namespace
{
QImage decode(const QString &base64)
{
    const QByteArray bytes = QByteArray::fromBase64(base64.toLatin1());
    if (bytes.isEmpty() || bytes.size() > 30 * 1024 * 1024) return {};
    QBuffer b;
    b.setData(bytes);
    b.open(QIODevice::ReadOnly);
    QImageReader r(&b);
    r.setAutoTransform(true);
    r.setAllocationLimit(256);
    return r.read();
}
}

ContactsApp *ContactsApp::instance()
{
    static ContactsApp *app = new ContactsApp;
    return app;
}

ContactsApp *ContactsApp::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(instance(), QJSEngine::CppOwnership);
    return instance();
}

ContactsApp::ContactsApp(QObject *parent) : QObject(parent)
{
    QSettings s(QStringLiteral("Zirah"), QStringLiteral("zirah-contacts"));
    m_lastFolder = s.value(QStringLiteral("lastFolder")).toString();
    if (m_lastFolder.isEmpty() || !QFileInfo(m_lastFolder).isDir()) {
        const QString downloads = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
        m_lastFolder = QFileInfo(downloads).isDir() ? downloads : QDir::homePath();
    }
}

QString ContactsApp::lastFolder() const { return m_lastFolder; }
QString ContactsApp::homeFolder() const { return QDir::homePath(); }

void ContactsApp::setLastFolder(const QString &path)
{
    if (path.isEmpty() || path == m_lastFolder) return;
    m_lastFolder = path;
    QSettings(QStringLiteral("Zirah"), QStringLiteral("zirah-contacts")).setValue(QStringLiteral("lastFolder"), path);
    emit lastFolderChanged();
}

QString ContactsApp::displayPath(const QString &path) const
{
    const QString home = QDir::homePath();
    if (path == home) return QStringLiteral("~");
    if (path.startsWith(home + '/')) return QStringLiteral("~") + path.mid(home.size());
    return path;
}

QString ContactsApp::fileName(const QString &path) const
{
    return QFileInfo(path.startsWith(QLatin1String("file:")) ? QUrl(path).toLocalFile() : path).fileName();
}

QVariantMap ContactsApp::pictureSize(const QString &base64) const
{
    const QImage img = decode(base64);
    if (img.isNull()) return {};
    return {{QStringLiteral("w"), img.width()}, {QStringLiteral("h"), img.height()}};
}

QString ContactsApp::crop(const QString &base64, qreal zoom, qreal dx, qreal dy, qreal view) const
{
    const QImage img = decode(base64);
    if (img.isNull() || view <= 0) return {};
    const qreal cover = view / qMin(img.width(), img.height());
    const qreal scale = cover * qMax<qreal>(1, zoom);
    // The square the circle sits in, in the picture's own pixels
    const qreal side = view / scale;
    const qreal cx = img.width() / 2.0 - dx / scale, cy = img.height() / 2.0 - dy / scale;
    const QRectF from(cx - side / 2, cy - side / 2, side, side);
    QImage out(512, 512, QImage::Format_RGB32);
    out.fill(Qt::white);
    {
        QPainter p(&out);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawImage(QRectF(0, 0, 512, 512), img, from);
    }
    QByteArray bytes;
    QBuffer b(&bytes);
    b.open(QIODevice::WriteOnly);
    out.save(&b, "JPEG", 88);
    return QString::fromLatin1(bytes.toBase64());
}

QString ContactsApp::styled(const QString &base64, const QString &look) const
{
    QImage img = decode(base64);
    if (img.isNull()) return {};
    if (img.width() > 600 || img.height() > 600) img = img.scaled(600, 600, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    img = img.convertToFormat(QImage::Format_ARGB32);
    const int w = img.width(), h = img.height();
    QList<float> grey(w * h);
    for (int y = 0; y < h; ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(img.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const QRgb c = line[x];
            const float g = 0.299f * qRed(c) + 0.587f * qGreen(c) + 0.114f * qBlue(c);
            // Mono: a little more contrast first, so faces don't dissolve into dots
            grey[y * w + x] = look == QLatin1String("mono") ? qBound(0.f, (g - 128.f) * 1.5f + 140.f, 255.f) : g;
            if (look == QLatin1String("muted"))
                line[x] = qRgb(int(qRed(c) + (g - qRed(c)) * 0.45f), int(qGreen(c) + (g - qGreen(c)) * 0.45f), int(qBlue(c) + (g - qBlue(c)) * 0.45f));
        }
    }
    if (look == QLatin1String("mono")) {
        // One bit, dithered (Floyd and Steinberg), as Mono shows every picture
        for (int y = 0; y < h; ++y) {
            QRgb *line = reinterpret_cast<QRgb *>(img.scanLine(y));
            for (int x = 0; x < w; ++x) {
                const float old = grey[y * w + x], now = old < 128 ? 0 : 255, err = old - now;
                line[x] = qRgb(int(now), int(now), int(now));
                if (x + 1 < w) grey[y * w + x + 1] += err * 7 / 16;
                if (y + 1 < h) {
                    if (x > 0) grey[(y + 1) * w + x - 1] += err * 3 / 16;
                    grey[(y + 1) * w + x] += err * 5 / 16;
                    if (x + 1 < w) grey[(y + 1) * w + x + 1] += err / 16;
                }
            }
        }
    }
    QByteArray bytes;
    QBuffer b(&bytes);
    b.open(QIODevice::WriteOnly);
    img.save(&b, "PNG");
    return QString::fromLatin1(bytes.toBase64());
}

void ContactsApp::takePicture(const QString &forName)
{
    auto *p = new QProcess(this);
    p->setStandardInputFile(QProcess::nullDevice());
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus status) {
        const QString path = QString::fromLocal8Bit(p->readAllStandardOutput()).trimmed().section(u'\n', -1);
        p->deleteLater();
        // Only a picture in Zirah Camera's own runtime folder is taken
        const QString from = QStringLiteral("/run/user/%1/").arg(::getuid());
        if (status == QProcess::NormalExit && code == 0 && path.startsWith(from) && path.endsWith(QLatin1String(".jpg")) && !path.contains(QLatin1String("/../")))
            emit pictureTaken(path);
    });
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        p->deleteLater();
        emit takeFailed(tr("Zirah Camera isn't installed."));
    });
    p->start(QStringLiteral("zirah-camera"), {QStringLiteral("--take"), QStringLiteral("--for"), forName.left(80)});
}

void ContactsApp::forgetTaken(const QString &path)
{
    if (path.startsWith(QStringLiteral("/run/user/%1/zirah-apps/camera/take-").arg(::getuid())) || path.contains(QLatin1String("/take-")))
        QFile::remove(path);
}

bool ContactsApp::launch(const QString &program, const QStringList &args) const
{
    static const QStringList allowed{QStringLiteral("zirah-mail"), QStringLiteral("zirah-calendar"), QStringLiteral("zirah-nearby")};
    if (!allowed.contains(program)) return false;
    return QProcess::startDetached(program, args);
}
