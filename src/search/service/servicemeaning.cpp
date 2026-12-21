// SPDX-License-Identifier: GPL-3.0-or-later
// Search by meaning's part of the service (docs/design.md, "Search by
// meaning"; the work itself is in src/meaning/search), and forgetting what
// left (travel mode; src/meaning/CONTRACT.md).
#include "kinds.h"
#include "scrubfile.h"
#include "service.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>
#include <QXmlStreamReader>

namespace
{
QString json(const QJsonObject &o) { return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)); }
QJsonObject object(const QString &s) { return QJsonDocument::fromJson(s.toUtf8()).object(); }

bool within(const QString &path, const QStringList &folders)
{
    for (const QString &f : folders)
        if (path == f || path.startsWith(f + QLatin1Char('/'))) return true;
    return false;
}

// The freedesktop list of recent files, without these: written anew, the old one scrubbed
bool forgetRecentlyUsed(const QStringList &paths)
{
    const QString list = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/recently-used.xbel");
    QFile f(list);
    if (!f.exists()) return true;
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QByteArray all = f.readAll();
    f.close();
    QByteArray kept;
    qsizetype at = 0;
    bool any = false;
    for (;;) {
        const qsizetype from = all.indexOf("<bookmark ", at);
        if (from < 0) break;
        const qsizetype close = all.indexOf("</bookmark>", from), tag = all.indexOf('>', from);
        if (tag < 0) break;
        const bool empty = all[tag - 1] == '/';
        const qsizetype end = empty ? tag + 1 : close < 0 ? all.size() : close + 11;
        QXmlStreamReader r(all.mid(from, tag + 1 - from) + (empty ? "" : "</bookmark>"));
        r.readNextStartElement();
        const QString path = QUrl(r.attributes().value(QLatin1String("href")).toString()).toLocalFile();
        if (within(path, paths)) {
            kept += all.mid(at, from - at);
            any = true;
        } else {
            kept += all.mid(at, end - at);
        }
        at = end;
    }
    if (!any) return true;
    kept += all.mid(at);
    zirah::scrubAndRemove(QFile::encodeName(list).constData());
    QSaveFile out(list);
    if (!out.open(QIODevice::WriteOnly)) return false;
    out.write(kept);
    return out.commit();
}
}

void Service::startMeaning()
{
    m_embedder = new zirah::meaning::BusEmbedder(this);
    m_meaning = new zirah::meaning::Meaning(&m_index, &m_settings, m_embedder, this);
    // Search's own reasons to hold still hold here too, but for the battery's, which has a switch of its own
    m_meaning->setHost([this]() -> QString {
        if (!m_settings.on()) return tr("Search is off");
        if (m_settings.pausedUntil() > QDateTime::currentSecsSinceEpoch() || (m_settings.pauseFullscreen() && m_holdUntil > QDateTime::currentSecsSinceEpoch())) return pauseReason();
        return {};
    }, [this] { return m_onBattery; });
    connect(m_meaning, &zirah::meaning::Meaning::changed, this, &Service::changedSoon);
    m_cleanTimer.setSingleShot(true);
    m_cleanTimer.setInterval(5000);
    connect(&m_cleanTimer, &QTimer::timeout, this, [this] {
        if (m_index.isOpen()) m_index.clean();
    });
    // Asked only when it's on: nothing starts the AI's service for those who never turn it on
    if (m_meaning->on()) m_embedder->refresh();
}

std::function<void(const QJsonObject &)> Service::later()
{
    if (!calledFromDBus()) return [](const QJsonObject &) {};
    setDelayedReply(true);
    return [this, conn = connection(), msg = message()](const QJsonObject &answer) mutable { conn.send(msg.createReply(json(shownInside(answer)))); };
}

// Cloud drives' kept files are shown where they live, in ~/Clouds
QJsonObject Service::shownInside(QJsonObject answer) const
{
    for (const char *k : {"files", "photos"})
        if (answer.contains(QLatin1String(k))) answer[QLatin1String(k)] = asShown(answer.value(QLatin1String(k)).toArray());
    if (answer.contains(QLatin1String("path")) && answer.contains(QLatin1String("folder"))) answer = asShown(QJsonArray{answer}).first().toObject();
    return answer;
}

QString Service::Meaning(const QString &text, const QString &options)
{
    const QJsonObject o = object(options);
    m_meaning->find(parse(text, o), o, later());
    return {};
}

QString Service::MeaningPreview(const QString &path, const QString &text, const QString &options)
{
    const QJsonObject o = object(options);
    m_meaning->preview(toLocal(path), parse(text, o), o, later());
    return {};
}

QString Service::Similar(const QString &path, const QString &words, const QString &options)
{
    const auto then = later();
    const QString local = toLocal(path);
    const QJsonObject o = object(options);
    if (!m_meaning->on() || m_meaning->hasRead(local)) {
        m_meaning->similar(local, words, o, {}, {}, then);
        return {};
    }
    // Not in the index yet (just saved, or dropped on the box): the sealed reader takes it apart now
    const kinds::Kind k = kinds::of(QFileInfo(local).fileName());
    if (!QFileInfo(local).isFile() || qstrlen(k.reader) == 0) { then({{"state", "unreadable"}, {"path", path}}); return {}; }
    m_ones.append({local, QString::fromLatin1(k.reader), [this, local, words, o, then](const QJsonObject &read) {
                       QStringList text;
                       for (const QJsonValue &p : read.value(QLatin1String("parts")).toArray()) text << p.toString();
                       m_meaning->similar(local, words, o, QByteArray::fromBase64(read.value(QLatin1String("thumb")).toString().toLatin1()), text, then);
                   }});
    readOne();
    return {};
}

void Service::readOne()
{
    if (!m_oneReader) {
        m_oneReader = new ReaderClient(this);
        connect(m_oneReader, &ReaderClient::done, this, [this](qint64, const QJsonObject &result) {
            if (m_ones.isEmpty()) return;
            const One one = m_ones.takeFirst();
            one.then(result);
            if (m_ones.isEmpty()) m_oneReader->stop();
            else readOne();
        });
    }
    if (m_ones.isEmpty() || m_oneReader->busy()) return;
    m_oneReader->read(1, m_ones.first().path, m_ones.first().kind, m_ones.first().kind == QLatin1String("photo") ? QStringLiteral("t") : QString());
}

QString Service::Read(const QString &path, const QString &question, int letters)
{
    m_meaning->read(toLocal(path), question, letters, later());
    return {};
}

QString Service::Topic(const QString &id, bool album, int limit) { return json(shownInside(m_meaning->topic(id, album, limit))); }
QString Service::Albums() { return json(m_meaning->albums()); }
void Service::Warm() { m_meaning->warm(); }
void Service::ReadNow() { m_meaning->readNow(); }

QString Service::Forget(const QStringList &given)
{
    QStringList paths;
    for (const QString &p : given) {
        const QString path = QDir::cleanPath(toLocal(::Settings::expand(p)));
        if (!path.startsWith(QLatin1Char('/')) || path == QLatin1String("/") || path == QDir::homePath()) return tr("That isn’t a file or folder search can forget.");
        paths << path;
    }
    if (paths.isEmpty()) return {};
    if (!m_index.isOpen()) return tr("Search’s index can’t be opened.");
    // Nothing of these may come back from a reader that's busy with one of them
    m_reader.stop();
    m_queue.clear();
    m_meaning->indexCloses();
    m_index.forget(paths);
    const bool recent = forgetRecentlyUsed(paths);
    m_meaning->indexOpened();
    m_meaning->filesChanged();
    m_pumpTimer.start(1000);
    m_countsAt = 0;
    changedSoon();
    if (m_index.damaged()) {
        // Made again from what's there: without these
        Rebuild();
        return {};
    }
    return recent ? QString() : tr("The list of recent files couldn’t be changed.");
}
