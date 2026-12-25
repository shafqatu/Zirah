#include "pimclient.h"

#include "wire.h"

#include <QBuffer>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QJSEngine>
#include <QJsonDocument>
#include <QSaveFile>
#include <QUrl>
#include <QCache>
#include <QPainter>
#include <QMutex>
#include <QQmlEngine>
#include <QtQml/qqmlengine.h>

namespace
{
QString localPath(const QString &pathOrUrl)
{
    if (pathOrUrl.startsWith("file:")) return QUrl(pathOrUrl).toLocalFile();
    return pathOrUrl;
}
}

PimClient::PimClient(Door door, bool watch, QObject *parent) : QObject(parent), m_door(door), m_watch(watch)
{
    connect(&m_socket, &QLocalSocket::connected, this, &PimClient::onReady);
    connect(&m_socket, &QLocalSocket::readyRead, this, [this] {
        m_buffer += m_socket.readAll();
        if (!pim::takeFrames(m_buffer, [this](const QJsonObject &o) { onFrame(o); })) m_socket.abort();
    });
    connect(&m_socket, &QLocalSocket::disconnected, this, [this] {
        const bool was = m_ready;
        m_ready = false;
        m_buffer.clear();
        // Asked but not answered: asked again once connected
        for (auto it = m_waiting.begin(); it != m_waiting.end(); ++it) it->sent = false;
        if (was) emit connectedChanged();
        m_retry.start(1000);
    });
    connect(&m_socket, &QLocalSocket::errorOccurred, this, [this](QLocalSocket::LocalSocketError) {
        if (m_socket.state() != QLocalSocket::ConnectedState) m_retry.start(2000);
    });
    m_retry.setSingleShot(true);
    connect(&m_retry, &QTimer::timeout, this, &PimClient::connectNow);
    m_expire.setInterval(5000);
    connect(&m_expire, &QTimer::timeout, this, [this] {
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        QList<qint64> old;
        for (auto it = m_waiting.cbegin(); it != m_waiting.cend(); ++it)
            if (now - it->since > (it->sent ? 120 : 30)) old << it.key();
        for (qint64 id : old) {
            Waiting w = m_waiting.take(id);
            if (w.answer) w.answer({{"error", tr("Zirah’s calendar service isn’t answering.")}});
        }
    });
    m_expire.start();
    connectNow();
}

PimClient::~PimClient()
{
    // Nothing of ours runs while it goes (its callers may be gone already)
    m_socket.disconnect();
    m_socket.abort();
}

void PimClient::connectNow()
{
    if (m_socket.state() != QLocalSocket::UnconnectedState) return;
    m_socket.connectToServer(m_door == MailDoor ? pim::mailSocketPath() : pim::socketPath());
}

void PimClient::onReady()
{
    m_ready = true;
    if (m_watch && m_door == Full) m_socket.write(pim::frame({{"op", "watch"}, {"id", 0}}));
    for (auto it = m_waiting.begin(); it != m_waiting.end(); ++it)
        if (!it->sent) {
            m_socket.write(pim::frame(it->request));
            it->sent = true;
        }
    emit connectedChanged();
    emit changed(QStringLiteral("connected"));
}

void PimClient::ask(const QString &op, const QJsonObject &args, Answer answer)
{
    QJsonObject req = args;
    const qint64 id = m_nextId++;
    req["op"] = op;
    req["id"] = double(id);
    Waiting w;
    w.answer = std::move(answer);
    w.since = QDateTime::currentSecsSinceEpoch();
    w.request = req;
    if (connected()) {
        m_socket.write(pim::frame(req));
        w.sent = true;
    } else connectNow();
    m_waiting.insert(id, w);
}

void PimClient::ask(const QString &op, const QVariantMap &args, const QJSValue &callback)
{
    QPointer<PimClient> self(this);
    QJSValue cb = callback;
    ask(op, QJsonObject::fromVariantMap(args), [self, cb](const QJsonObject &answer) mutable {
        if (!self || !cb.isCallable()) return;
        QJSEngine *engine = qjsEngine(self);
        if (!engine) return;
        cb.call({engine->toScriptValue(answer.toVariantMap())});
    });
}

void PimClient::onFrame(const QJsonObject &o)
{
    if (o.contains("push")) {
        const QString what = o.value("push").toString();
        if (what == "reminder") emit reminder(o.value("note").toObject().toVariantMap());
        else if (what == "changed") emit changed(o.value("what").toString());
        return;
    }
    // (0.9.9, clang-tidy: a double past qint64's range, or not a number,
    // made the old qint64(toDouble()) undefined. toInteger() gives 0 then.)
    const qint64 id = o.value("id").toInteger();
    if (id == 0) return;   // the watch's answer, or no usable id
    Waiting w = m_waiting.take(id);
    if (w.answer) w.answer(o);
}

QString PimClient::readText(const QString &pathOrUrl) const
{
    QFile f(localPath(pathOrUrl));
    if (!f.open(QIODevice::ReadOnly)) return {};
    if (f.size() > 32 * 1024 * 1024) return {};
    return QString::fromUtf8(f.readAll());
}

QString PimClient::writeText(const QString &pathOrUrl, const QString &text) const
{
    QSaveFile f(localPath(pathOrUrl));
    if (!f.open(QIODevice::WriteOnly)) return tr("%1 can’t be written.").arg(QFileInfo(localPath(pathOrUrl)).fileName());
    f.write(text.toUtf8());
    if (!f.commit()) return tr("%1 couldn’t be saved.").arg(QFileInfo(localPath(pathOrUrl)).fileName());
    return {};
}

QString PimClient::readPicture(const QString &pathOrUrl) const
{
    QFile f(localPath(pathOrUrl));
    if (!f.open(QIODevice::ReadOnly) || f.size() > 30 * 1024 * 1024) return {};
    const QByteArray bytes = f.readAll();
    QBuffer b;
    b.setData(bytes);
    b.open(QIODevice::ReadOnly);
    QImageReader r(&b);
    if (!r.canRead()) return {};
    return QString::fromLatin1(bytes.toBase64());
}

// ---- pictures -----------------------------------------------------------------------------------------

namespace
{
QMutex photoLock;
QCache<QString, QImage> &photoCache()
{
    static QCache<QString, QImage> cache(400);
    return cache;
}
}

PimPhotos::PimPhotos() : QQuickImageProvider(QQuickImageProvider::Image, QQmlImageProviderBase::ForceAsynchronousImageLoading) {}

QImage PimPhotos::requestImage(const QString &id, QSize *size, const QSize &requested)
{
    // id: "<uid>" or "<uid>?<anything that changes when the picture does>"
    const QString uid = id.section('?', 0, 0);
    QImage img;
    {
        QMutexLocker lock(&photoLock);
        if (QImage *c = photoCache().object(id)) img = *c;
    }
    if (img.isNull()) {
        // Its own connection, in the loader's thread
        QLocalSocket s;
        s.connectToServer(pim::socketPath());
        if (s.waitForConnected(1000)) {
            s.write(pim::frame({{"op", "photo"}, {"uid", uid}, {"id", 1}}));
            s.flush();
            QByteArray buf;
            QJsonObject answer;
            bool got = false;
            while (!got && s.waitForReadyRead(3000)) {
                buf += s.readAll();
                pim::takeFrames(buf, [&](const QJsonObject &o) { answer = o; got = true; });
            }
            const QByteArray bytes = QByteArray::fromBase64(answer.value("photo").toString().toLatin1());
            if (!bytes.isEmpty()) img.loadFromData(bytes);
        }
        if (!img.isNull()) {
            QMutexLocker lock(&photoLock);
            photoCache().insert(id, new QImage(img));
        }
    }
    if (img.isNull()) {
        img = QImage(1, 1, QImage::Format_ARGB32);
        img.fill(Qt::transparent);
    }
    if (size) *size = img.size();
    if (requested.isValid() && !requested.isEmpty() && img.width() > 1)
        img = img.scaled(requested, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    // The theme's look, drawn here so it works on any renderer (no shaders):
    // "&round" a circle, "&mono" one bit (Mono), "&muted" less colour (Unix Classic)
    const QStringList looks = id.section('?', 1).split('&');
    if (img.width() > 1 && (looks.contains("round") || looks.contains("mono") || looks.contains("muted")))
        img = dressPhoto(img, looks.contains("round"), looks.contains("mono"), looks.contains("muted"));
    return img;
}

QImage dressPhoto(const QImage &source, bool round, bool mono, bool muted)
{
    // A square from the middle
    const int side = qMin(source.width(), source.height());
    QImage img = source.copy((source.width() - side) / 2, (source.height() - side) / 2, side, side).convertToFormat(QImage::Format_ARGB32);
    if (mono || muted) {
        // Grey (Mono then dithers it to black and white, Floyd and Steinberg)
        QList<float> grey(side * side);
        for (int y = 0; y < side; ++y) {
            QRgb *line = reinterpret_cast<QRgb *>(img.scanLine(y));
            for (int x = 0; x < side; ++x) {
                const QRgb c = line[x];
                const float g = 0.299f * qRed(c) + 0.587f * qGreen(c) + 0.114f * qBlue(c);
                if (muted && !mono) {
                    const float k = 0.45f;   // keep 55% of the colour
                    line[x] = qRgba(int(qRed(c) + (g - qRed(c)) * k), int(qGreen(c) + (g - qGreen(c)) * k), int(qBlue(c) + (g - qBlue(c)) * k), qAlpha(c));
                }
                // Mono: a little more contrast first, so faces don't dissolve into dots
                grey[y * side + x] = mono ? qBound(0.f, (g - 128.f) * 1.5f + 140.f, 255.f) : g;
            }
        }
        if (mono) {
            for (int y = 0; y < side; ++y) {
                QRgb *line = reinterpret_cast<QRgb *>(img.scanLine(y));
                for (int x = 0; x < side; ++x) {
                    const float old = grey[y * side + x];
                    const float now = old < 128 ? 0 : 255;
                    const float err = old - now;
                    line[x] = qRgba(int(now), int(now), int(now), 255);
                    if (x + 1 < side) grey[y * side + x + 1] += err * 7 / 16;
                    if (y + 1 < side) {
                        if (x > 0) grey[(y + 1) * side + x - 1] += err * 3 / 16;
                        grey[(y + 1) * side + x] += err * 5 / 16;
                        if (x + 1 < side) grey[(y + 1) * side + x + 1] += err * 1 / 16;
                    }
                }
            }
        }
    }
    if (!round) return img;
    QImage out(side, side, QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(QBrush(img));
    p.setPen(Qt::NoPen);
    p.drawEllipse(QRectF(0, 0, side, side));
    return out;
}

PimClient *registerPim(QQmlEngine &engine, bool watch)
{
    auto *client = new PimClient(PimClient::Full, watch, &engine);
    qmlRegisterSingletonInstance("Zirah.Pim", 1, 0, "Pim", client);
    engine.addImageProvider(QStringLiteral("pim"), new PimPhotos);
    return client;
}
