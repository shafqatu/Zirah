#include "remoteclip.h"
#include "clipwatch.h"
#include "remotefonts.h"
#include "typing.h"

#include <QCoreApplication>
#include <QList>
#include <QSocketNotifier>
#include <QStringDecoder>

#include <cerrno>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>

namespace
{
// src/remotedesktop/media.h, clip::
constexpr uint8_t kPut = 0x01, kCopied = 0x02, kSet = 0x03;
constexpr uint8_t kText = 1, kPng = 2;
constexpr qsizetype kMostText = 1 << 20;        // what ClipboardWatch reads of text
constexpr qsizetype kMostPicture = 16 << 20;    // and of a picture
constexpr qsizetype kMostMessage = kMostPicture + 16;
constexpr qsizetype kMostWaiting = 3 * kMostMessage;   // to a screen's program that isn't reading: no more
constexpr quint32 kMostSide = 16384;
constexpr quint64 kMostPixels = 64ull << 20;

const QStringList kTextKinds = {QStringLiteral("text/plain;charset=utf-8"), QStringLiteral("UTF8_STRING"), QStringLiteral("text/plain"),
                                QStringLiteral("TEXT"), QStringLiteral("STRING")};

quint32 u32(const QByteArray &b, qsizetype at)
{
    return quint32(quint8(b[at])) << 24 | quint32(quint8(b[at + 1])) << 16 | quint32(quint8(b[at + 2])) << 8 | quint8(b[at + 3]);
}

QByteArray be32(quint32 v)
{
    QByteArray b(4, 0);
    for (int i = 0; i < 4; ++i) b[i] = char(v >> (24 - 8 * i));
    return b;
}
}

RemoteClip *RemoteClip::instance()
{
    static RemoteClip *self = new RemoteClip(QCoreApplication::instance());
    return self;
}

RemoteClip::RemoteClip(QObject *parent) : QObject(parent) {}

bool RemoteClip::goodPicture(const QByteArray &b)
{
    // A PNG says its size in its first chunk: one that would take gigabytes
    // to open is refused before any app here opens it
    static const QByteArray signature("\x89PNG\r\n\x1a\n\0\0\0\x0dIHDR", 16);
    if (b.size() < 33 || b.size() > kMostPicture || !b.startsWith(signature)) return false;
    const quint32 w = u32(b, 16), h = u32(b, 20);
    return w > 0 && h > 0 && w <= kMostSide && h <= kMostSide && quint64(w) * h <= kMostPixels;
}

void RemoteClip::start(const QString &id, int fd, bool toHere, bool fromHere)
{
    if (fd < 0) return;
    if (m_conns.contains(id)) drop(id);
    if (!m_watching) {
        ClipboardWatch *w = ClipboardWatch::instance();
        if (!w) w = new ClipboardWatch(QCoreApplication::instance());
        connect(w, &ClipboardWatch::copiedData, this, &RemoteClip::copied);
        m_watching = true;
    }
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
    Conn c;
    c.fd = fd;
    c.read = new QSocketNotifier(qintptr(fd), QSocketNotifier::Read, this);
    c.write = new QSocketNotifier(qintptr(fd), QSocketNotifier::Write, this);
    c.write->setEnabled(false);
    c.toHere = toHere;
    c.fromHere = fromHere;
    connect(c.read, &QSocketNotifier::activated, this, [this, id] { readable(id); });
    connect(c.write, &QSocketNotifier::activated, this, [this, id] { writable(id); });
    m_conns.insert(id, c);
}

void RemoteClip::ended(const QString &id)
{
    if (m_conns.contains(id)) drop(id);
}

void RemoteClip::turnOff(const QString &id, bool toHere, bool fromHere)
{
    auto it = m_conns.find(id);
    if (it == m_conns.end()) return;
    if (toHere) it->toHere = false;
    if (fromHere) it->fromHere = false;
    if (!it->toHere && !it->fromHere) drop(id);
}

void RemoteClip::drop(const QString &id)
{
    Conn c = m_conns.take(id);
    if (c.read) c.read->deleteLater();
    if (c.write) c.write->deleteLater();
    if (c.fd >= 0) ::close(c.fd);
}

void RemoteClip::readable(const QString &id)
{
    auto it = m_conns.find(id);
    if (it == m_conns.end()) return;
    char buf[65536];
    for (;;) {
        const ssize_t n = ::recv(it->fd, buf, sizeof buf, MSG_DONTWAIT);
        if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) {
            drop(id);   // its screen's program ended
            return;
        }
        if (n < 0) break;
        it->in.append(buf, qsizetype(n));
        if (it->in.size() > kMostMessage + 5) break;   // (a message is taken out below)
    }
    // Copies that came together: only the last goes on this clipboard (each
    // is a new copy there, which every program hears of); the others are said
    // to be passed over
    QList<QByteArray> puts;
    while (it->in.size() >= 5) {
        const quint32 len = u32(it->in, 0);
        if (len == 0 || len > kMostMessage) {
            drop(id);
            return;
        }
        if (it->in.size() < qsizetype(4 + len)) break;
        const uint8_t kind = uint8_t(it->in[4]);
        if (kind == kPut && len >= 7) puts.append(it->in.mid(5, len - 1));
        it->in.remove(0, 4 + len);
    }
    // (the last first: a key held back until a copy is there goes after it)
    if (puts.isEmpty()) return;
    put(id, puts.last());
    for (qsizetype i = 0; i + 1 < puts.size() && m_conns.contains(id); ++i) send(id, kSet, puts[i].left(4) + char(0));
}

void RemoteClip::writable(const QString &id)
{
    auto it = m_conns.find(id);
    if (it == m_conns.end()) return;
    while (!it->out.isEmpty()) {
        const ssize_t n = ::send(it->fd, it->out.constData(), size_t(it->out.size()), MSG_DONTWAIT | MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EAGAIN || errno == EINTR) break;
            drop(id);
            return;
        }
        it->out.remove(0, qsizetype(n));
    }
    it->write->setEnabled(!it->out.isEmpty());
}

void RemoteClip::send(const QString &id, uint8_t kind, const QByteArray &body)
{
    auto it = m_conns.find(id);
    if (it == m_conns.end() || it->out.size() > kMostWaiting) return;
    it->out += be32(quint32(body.size() + 1)) + char(kind) + body;
    writable(id);
}

void RemoteClip::put(const QString &id, const QByteArray &body)
{
    if (body.size() < 6) return;
    const QByteArray n = body.left(4);
    const uint8_t what = uint8_t(body[4]);
    const QByteArray data = body.mid(5);
    auto answer = [&](bool ok) { send(id, kSet, n + char(ok ? 1 : 0)); };
    // (copying to this Zirah off by the rules: nothing of theirs goes on it)
    if (!m_conns.value(id).toHere) return answer(false);
    ClipboardWatch *w = ClipboardWatch::instance();
    // Nothing goes on this clipboard while this Zirah is locked
    if (!w || !w->ready() || Typing::locked()) return answer(false);
    if (what == kText && data.size() <= kMostText) {
        QStringDecoder utf8(QStringDecoder::Utf8);
        const QString text = utf8(data);
        if (utf8.hasError() || text.isEmpty()) return answer(false);
        w->setText(text, QStringLiteral("remote"));
        RemoteFonts::instance()->came(id, text);   // (letters with no font here: offered once)
        emit carried(id, true, false, data.size());
        return answer(true);
    }
    if (what == kPng && goodPicture(data)) {
        w->setData({{QStringLiteral("image/png"), data}}, QStringLiteral("remote"));
        emit carried(id, true, true, data.size());
        return answer(true);
    }
    answer(false);
}

void RemoteClip::copied(const QHash<QString, QByteArray> &data, bool secret)
{
    // A copy here (not the shell's own, so never one that came from an app):
    // to everyone working here. Text if it has text; else a picture
    if (secret || m_conns.isEmpty() || Typing::locked()) return;
    QByteArray out;
    for (const QString &k : kTextKinds) {
        const QByteArray t = data.value(k);
        if (!t.isEmpty() && t.size() <= kMostText) {
            out = char(kText) + t;
            break;
        }
    }
    if (out.isEmpty() && goodPicture(data.value(QStringLiteral("image/png")))) out = char(kPng) + data.value(QStringLiteral("image/png"));
    if (out.isEmpty()) return;
    for (const QString &id : m_conns.keys()) {
        // (copying from this Zirah off by the rules: not to them)
        if (!m_conns.value(id).fromHere) continue;
        send(id, kCopied, out);
        emit carried(id, false, out.at(0) == char(kPng), out.size() - 1);
    }
}
