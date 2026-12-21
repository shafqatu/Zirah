// SPDX-License-Identifier: GPL-3.0-or-later
#include "embedder.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QJsonDocument>
#include <QTimer>

#include <cstring>

namespace zirah::meaning
{
namespace
{
QDBusMessage call(const char *method)
{
    return QDBusMessage::createMethodCall(QStringLiteral("org.zirah.AI"), QStringLiteral("/org/zirah/AI/Meaning"), QStringLiteral("org.zirah.AI.Meaning1"), QLatin1String(method));
}
}

QString questionText(const QString &words) { return QStringLiteral("task: search result | query: ") + words; }

QString paperText(const QString &title, const QString &text)
{
    QString t = title.simplified().left(120);
    t.replace(QLatin1Char('|'), QLatin1Char(' '));
    return QStringLiteral("title: %1 | text: %2").arg(t.isEmpty() ? QStringLiteral("none") : t, text);
}

QJsonObject pictureItem(const QByteArray &jpeg, const QString &words)
{
    QJsonObject o{{"jpeg", QString::fromLatin1(jpeg.toBase64())}};
    if (!words.isEmpty()) o["words"] = words;
    return o;
}

BusEmbedder::BusEmbedder(QObject *parent) : Embedder(parent)
{
    QDBusConnection::systemBus().connect(QStringLiteral("org.zirah.AI"), QStringLiteral("/org/zirah/AI/Meaning"), QStringLiteral("org.zirah.AI.Meaning1"),
                                         QStringLiteral("Changed"), this, SLOT(remoteChanged()));
}

void BusEmbedder::remoteChanged() { refresh(); }

void BusEmbedder::refresh()
{
    if (m_asking) { m_again = true; return; }
    m_asking = true;
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(call("Status"), 15000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        m_asking = false;
        const QDBusPendingReply<QString> r = *w;
        const QJsonObject was = m_status;
        if (r.isValid()) m_status = QJsonDocument::fromJson(r.value().toUtf8()).object();
        if (m_status != was) emit changed();
        if (std::exchange(m_again, false)) refresh();
    });
}

void BusEmbedder::ask(const QJsonArray &items, bool hurry, const Then &then)
{
    QDBusMessage m = call("Embed");
    m << QString::fromUtf8(QJsonDocument(QJsonObject{{"items", items}, {"hurry", hurry}}).toJson(QJsonDocument::Compact));
    // The first one waits for the model to be read in; a picture takes seconds
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, hurry ? 60 * 1000 : 10 * 60 * 1000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [w, then, count = items.size()] {
        w->deleteLater();
        const QDBusPendingReply<QString> r = *w;
        if (!r.isValid()) {
            then(r.error().message().isEmpty() ? QStringLiteral("engine") : r.error().message(), {});
            return;
        }
        QList<QList<float>> out(count);
        const QJsonArray numbers = QJsonDocument::fromJson(r.value().toUtf8()).object().value(QLatin1String("numbers")).toArray();
        for (qsizetype i = 0; i < qMin<qsizetype>(count, numbers.size()); ++i) {
            const QByteArray raw = QByteArray::fromBase64(numbers.at(i).toString().toLatin1());
            out[i].resize(raw.size() / qsizetype(sizeof(float)));
            if (!raw.isEmpty()) memcpy(out[i].data(), raw.constData(), size_t(out[i].size()) * sizeof(float));
        }
        then({}, out);
    });
}

void BusEmbedder::warm() { QDBusConnection::systemBus().asyncCall(call("Warm"), 15000); }
void BusEmbedder::rest() { QDBusConnection::systemBus().asyncCall(call("Rest"), 15000); }

void BusEmbedder::fetch(bool pictures)
{
    QDBusMessage m = call("Get");
    m << pictures;
    QDBusConnection::systemBus().asyncCall(m, 30000);
}
}
