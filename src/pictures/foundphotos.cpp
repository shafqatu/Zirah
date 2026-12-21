// SPDX-License-Identifier: GPL-3.0-or-later
#include "foundphotos.h"

#include "askopener.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QStandardPaths>
#include <QTimer>

namespace Pictures
{
void FoundPhotos::ask(const QJsonObject &question, const std::function<void(const QJsonObject &)> &then)
{
    const QString run = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    auto *s = new QLocalSocket(this);
    auto finished = std::make_shared<bool>(false);
    auto finish = [s, then, finished] {
        if (*finished) return;
        *finished = true;
        then(QJsonDocument::fromJson(s->readAll()).object());
        s->deleteLater();
    };
    connect(s, &QLocalSocket::disconnected, this, finish);
    connect(s, &QLocalSocket::errorOccurred, this, finish);
    // The first question may wait while the model is read from a slow disk
    QTimer::singleShot(65 * 1000, s, finish);
    connect(s, &QLocalSocket::connected, s, [s, question] { s->write(QJsonDocument(question).toJson(QJsonDocument::Compact) + '\n'); });
    s->connectToServer(run + QStringLiteral("/zirah-search-pictures/socket"));
}

void FoundPhotos::load()
{
    ask({{"do", "albums"}}, [this](const QJsonObject &o) {
        m_state = o.isEmpty() ? QStringLiteral("none") : o.value(QLatin1String("state")).toString();
        m_albums = o.value(QLatin1String("albums")).toArray().toVariantList();
        m_looked = o.value(QLatin1String("read")).toInt();
        emit changed();
    });
}

void FoundPhotos::show(const QJsonObject &o)
{
    m_busy = false;
    m_photos = o.value(QLatin1String("photos")).toArray().toVariantList();
    m_total = qMax(o.value(QLatin1String("total")).toInt(), int(m_photos.size()));
    const QString state = o.value(QLatin1String("state")).toString();
    const QJsonObject time = o.value(QLatin1String("time")).toObject();
    if (state == QLatin1String("language"))
        m_note = tr("Pictures can’t be found in %1 yet: it would often be wrong. Try the words in Urdu, English or another language.").arg(o.value(QLatin1String("askedName")).toString());
    else if (!o.value(QLatin1String("trouble")).toString().isEmpty()) m_note = o.value(QLatin1String("trouble")).toString();
    else if (o.isEmpty()) m_note = tr("Search isn’t answering just now.");
    else if (m_photos.isEmpty()) m_note = tr("None of your pictures is close to that.");
    else if (time.value(QLatin1String("nothing")).toBool()) m_note = tr("Nothing from %1. These are from other times.").arg(time.value(QLatin1String("label")).toString());
    else if (time.contains(QLatin1String("label"))) m_note = tr("From %1").arg(time.value(QLatin1String("label")).toString());
    else m_note.clear();
    emit shownChanged();
}

void FoundPhotos::find(const QString &words)
{
    const QString w = words.simplified();
    if (w.isEmpty()) { back(); return; }
    const quint64 turn = ++m_turn;
    m_title = w;
    m_words = true;
    m_busy = true;
    m_note.clear();
    emit shownChanged();
    ask({{"do", "photos"}, {"words", w}}, [this, turn](const QJsonObject &o) { if (turn == m_turn) show(o); });
}

void FoundPhotos::openAlbum(const QString &id, const QString &label)
{
    const quint64 turn = ++m_turn;
    m_title = label;
    m_words = false;
    m_busy = true;
    m_photos.clear();
    m_note.clear();
    emit shownChanged();
    ask({{"do", "album"}, {"id", id}}, [this, turn](const QJsonObject &o) { if (turn == m_turn) show(o); });
}

void FoundPhotos::back()
{
    ++m_turn;
    m_title.clear();
    m_note.clear();
    m_photos.clear();
    m_total = 0;
    m_words = m_busy = false;
    emit shownChanged();
}

QStringList FoundPhotos::paths() const
{
    QStringList out;
    for (const QVariant &p : m_photos) out << p.toMap().value(QStringLiteral("path")).toString();
    return out;
}

void FoundPhotos::findSimilar(const QString &path) { ask({{"do", "similar"}, {"path", path}}, [](const QJsonObject &) {}); }
void FoundPhotos::openSettings() { zirah::askOpener({QStringLiteral("search")}); }
}
