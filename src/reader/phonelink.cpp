#include "phonelink.h"
#include "helperlink.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMutex>
#include <QPainter>
#include <QQmlEngine>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTemporaryFile>
#include <QUrl>

#include <qrencode.h>
#include <sodium.h>

namespace {

constexpr qint64 kMaxLocked = (25 << 20);   // the helper's limit for one page

// Where the helper puts locked pages; nothing else is read (or deleted) for it
QString phoneDir()
{
    const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    return runtime.isEmpty() ? QString() : QFileInfo(runtime + QStringLiteral("/zirah-reader/phone")).canonicalFilePath();
}

bool isLockedPage(const QString &file)
{
    static const QRegularExpression name(QStringLiteral("^page-[0-9]{1,6}\\.locked$"));
    const QFileInfo fi(file);
    const QString dir = phoneDir();
    return !dir.isEmpty() && name.match(fi.fileName()).hasMatch() && !fi.isSymLink() && fi.isFile()
           && QFileInfo(fi.absolutePath()).canonicalFilePath() == dir;
}

// What the photo is, for its file's name (Zirah Reader reads it either way)
QString suffixOf(const QByteArray &data)
{
    if (data.startsWith("\xFF\xD8\xFF")) return QStringLiteral(".jpg");
    if (data.startsWith("\x89PNG")) return QStringLiteral(".png");
    if (data.size() > 12 && data.mid(4, 4) == "ftyp") return QStringLiteral(".heic");
    if (data.startsWith("RIFF") && data.mid(8, 4) == "WEBP") return QStringLiteral(".webp");
    return QStringLiteral(".img");
}

QMutex g_codesLock;
QHash<QString, QString> g_codes;   // provider id → the code's text

}   // namespace

// ---- PhoneLink --------------------------------------------------------------

PhoneLink::PhoneLink(QObject *parent) : QObject(parent), m_helper(HelperLink::shared())
{
    m_clock.setInterval(1000);
    connect(&m_clock, &QTimer::timeout, this, &PhoneLink::tick);
    connect(m_helper, &HelperLink::phoneState, this, &PhoneLink::onState);
    connect(m_helper, &HelperLink::phonePage, this, &PhoneLink::onPage);
    connect(m_helper, &HelperLink::phoneTime, this, [this](qint64 expires) {
        if (m_state != QLatin1String("open")) return;
        m_expires = expires;
        tick();
    });
    connect(m_helper, &HelperLink::phoneJoined, this, [this](const QString &agent) {
        if (m_state != QLatin1String("open") || agent == m_joined) return;
        m_joined = agent;
        emit joinedNameChanged();
    });
    connect(m_helper, &HelperLink::helperFailed, this, [this](const QString &why) {
        if (m_state != QLatin1String("starting") && m_state != QLatin1String("open")) return;
        forgetKey();
        m_error = why;
        setState(QStringLiteral("error"));
    });
}

PhoneLink::~PhoneLink()
{
    if (m_helper && (m_state == QLatin1String("starting") || m_state == QLatin1String("open"))) m_helper->phoneStop();
    forgetKey();
}

void PhoneLink::componentComplete()
{
    if (QQmlEngine *engine = qmlEngine(this); engine && !engine->imageProvider(QStringLiteral("phoneqr")))
        engine->addImageProvider(QStringLiteral("phoneqr"), new PhoneQrProvider);
}

void PhoneLink::start()
{
    if (sodium_init() < 0) {
        m_error = tr("Phone scanning can’t lock pages on this computer.");
        setState(QStringLiteral("error"));
        return;
    }
    forgetKey();
    // A new key for each code, from the system's own random source
    m_key.resize(crypto_secretbox_KEYBYTES);
    randombytes_buf(m_key.data(), size_t(m_key.size()));
    m_error.clear();
    if (m_pages) {
        m_pages = 0;
        emit pagesInChanged();
    }
    if (!m_joined.isEmpty()) {
        m_joined.clear();
        emit joinedNameChanged();
    }
    setState(QStringLiteral("starting"));
    if (m_helper) m_helper->phoneStart();
}

void PhoneLink::stop()
{
    const bool on = m_state == QLatin1String("starting") || m_state == QLatin1String("open");
    forgetKey();
    setState(QString());
    if (on && m_helper) m_helper->phoneStop();
}

void PhoneLink::askAgain(int n, const QString &label)
{
    if (m_state == QLatin1String("open") && m_helper) m_helper->phoneAgain(n, label);
}

void PhoneLink::onState(const QString &state, const QVariantMap &info)
{
    if (state == QLatin1String("open")) {
        if (m_state != QLatin1String("starting") || m_key.isEmpty()) return;   // stopped meanwhile
        const QString url = info.value(QStringLiteral("url")).toString();
        // The key goes after the #: the phone's browser keeps it to itself
        const QByteArray key = m_key.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
        m_qrId = PhoneQrProvider::put(url + u'#' + QString::fromLatin1(key));
        m_address = QUrl(url).authority();
        m_expires = info.value(QStringLiteral("expires")).toLongLong();
        m_network = info.value(QStringLiteral("network")).toString();
        emit networkChanged();
        emit qrSourceChanged();
        m_clock.start();
        tick();
        setState(QStringLiteral("open"));
    } else if (state == QLatin1String("untrusted")) {
        if (m_state.isEmpty()) return;
        forgetKey();
        m_network = info.value(QStringLiteral("network")).toString();
        emit networkChanged();
        setState(QStringLiteral("untrusted"));
    } else if (state == QLatin1String("error")) {
        if (m_state.isEmpty()) return;
        forgetKey();
        m_error = info.value(QStringLiteral("message")).toString();
        setState(QStringLiteral("error"));
    } else if (state == QLatin1String("closed")) {
        if (m_state != QLatin1String("open")) return;
        forgetKey();
        setState(QString());
        emit closed(info.value(QStringLiteral("why")).toString());
    }
}

void PhoneLink::onPage(int n, const QString &file, int again)
{
    // Only the helper's own page files, by name, in its folder: anything else
    // is left alone (a helper gone wrong mustn't make Zirah Reader read or
    // delete other files)
    if (!isLockedPage(file)) return;
    QFile f(file);
    const QByteArray locked = f.size() <= kMaxLocked && f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    f.close();
    QFile::remove(file);
    if (m_key.size() != crypto_secretbox_KEYBYTES) return;   // no code showing: nothing to open it with
    const qsizetype head = crypto_secretbox_NONCEBYTES + crypto_secretbox_MACBYTES;
    if (locked.size() <= head) {
        emit pageRefused(n, tr("A page came in that wasn’t locked with this code’s key."));
        return;
    }
    // nonce ‖ secretbox(photo): the phone's nacl.secretbox, opened here
    QByteArray photo(locked.size() - head, Qt::Uninitialized);
    const auto *in = reinterpret_cast<const unsigned char *>(locked.constData());
    if (crypto_secretbox_open_easy(reinterpret_cast<unsigned char *>(photo.data()), in + crypto_secretbox_NONCEBYTES,
                                   locked.size() - crypto_secretbox_NONCEBYTES, in, reinterpret_cast<const unsigned char *>(m_key.constData())) != 0) {
        emit pageRefused(n, tr("A page came in that wasn’t locked with this code’s key."));
        return;
    }
    // A private file (QTemporaryFile makes it 0600) outside the helper's
    // reach: its profile can't read the temporary folder
    QTemporaryFile out(QDir::tempPath() + QStringLiteral("/zirah-reader-phone-XXXXXX") + suffixOf(photo));
    out.setAutoRemove(false);
    const bool ok = out.open() && out.write(photo) == photo.size() && out.flush();
    const QString path = out.fileName();
    out.close();
    sodium_memzero(photo.data(), size_t(photo.size()));
    if (!ok) {
        QFile::remove(path);
        emit pageRefused(n, tr("There’s no room for the page on this computer."));
        return;
    }
    ++m_pages;
    emit pagesInChanged();
    emit pageArrived(path, n);
    if (again > 0) emit pageRetaken(n, again);
}

void PhoneLink::forgetKey()
{
    if (!m_key.isEmpty()) sodium_memzero(m_key.data(), size_t(m_key.size()));
    m_key.clear();
    if (!m_qrId.isEmpty()) {
        PhoneQrProvider::forget(m_qrId);
        m_qrId.clear();
        m_address.clear();
        emit qrSourceChanged();
    }
    m_clock.stop();
    m_expires = 0;
    if (m_left) {
        m_left = 0;
        emit secondsLeftChanged();
    }
}

void PhoneLink::setState(const QString &state)
{
    if (state == m_state) return;
    m_state = state;
    emit stateChanged();
}

void PhoneLink::tick()
{
    const int left = int(qMax<qint64>(0, m_expires - QDateTime::currentSecsSinceEpoch()));
    if (left == m_left) return;
    m_left = left;
    emit secondsLeftChanged();
}

// ---- PhoneQrProvider -----------------------------------------------------

PhoneQrProvider::PhoneQrProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

QString PhoneQrProvider::put(const QString &text)
{
    const QString id = QString::number(QRandomGenerator::global()->generate64(), 16);
    const QMutexLocker lock(&g_codesLock);
    g_codes.insert(id, text);
    return id;
}

void PhoneQrProvider::forget(const QString &id)
{
    const QMutexLocker lock(&g_codesLock);
    g_codes.remove(id);
}

QString PhoneQrProvider::textOf(const QString &id)
{
    const QMutexLocker lock(&g_codesLock);
    return g_codes.value(id);
}

QImage PhoneQrProvider::render(const QString &text, int width)
{
    const QByteArray utf8 = text.toUtf8();
    QRcode *qr = QRcode_encodeString(utf8.constData(), 0, QR_ECLEVEL_M, QR_MODE_8, 1);
    if (!qr) return {};
    constexpr int quiet = 4;   // the white border readers need, in modules
    const int modules = qr->width + 2 * quiet;
    const int px = width > 0 ? qMax(1, width / modules) : 8;
    QImage img(modules * px, modules * px, QImage::Format_RGB32);
    img.fill(Qt::white);
    QPainter p(&img);
    const QColor dark(0x0B, 0x0F, 0x17);
    for (int y = 0; y < qr->width; ++y)
        for (int x = 0; x < qr->width; ++x)
            if (qr->data[y * qr->width + x] & 1) p.fillRect((x + quiet) * px, (y + quiet) * px, px, px, dark);
    p.end();
    QRcode_free(qr);
    return img;
}

QImage PhoneQrProvider::requestImage(const QString &id, QSize *size, const QSize &requestedSize)
{
    const QString text = textOf(id);
    QImage img = text.isEmpty() ? QImage() : render(text, requestedSize.width());
    if (img.isNull()) {
        img = QImage(1, 1, QImage::Format_RGB32);
        img.fill(Qt::white);
    }
    if (size) *size = img.size();
    return img;
}
