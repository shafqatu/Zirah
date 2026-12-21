#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// How search asks the model: through zirah-aid on the system bus
// (src/meaning/engine/meaningservice.h), never the engine itself. Tests put
// their own in its place.
#include "vectors.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QString>

#include <functional>

namespace zirah::meaning
{
/** The words the model was taught to expect around each kind of text */
QString questionText(const QString &words);
QString paperText(const QString &title, const QString &text);
QJsonObject pictureItem(const QByteArray &jpeg, const QString &words = {});

class Embedder : public QObject
{
    Q_OBJECT
  public:
    using Then = std::function<void(const QString &why, const QList<QList<float>> &numbers)>;
    using QObject::QObject;
    /** items: texts (questionText, paperText) and pictureItem()s; one answer, later. `hurry`: someone's waiting */
    virtual void ask(const QJsonArray &items, bool hurry, const Then &then) = 0;
    /** The search box opened */
    virtual void warm() {}
    /** The person is back: whatever was asked without a hurry is let go of */
    virtual void rest() {}
    /** Fetch the model, or its pictures part too */
    virtual void fetch(bool pictures) { Q_UNUSED(pictures) }
    /** {words: {here, bytes}, pictures: …, state, why, done, total, …}: as last heard */
    virtual QJsonObject status() const = 0;
    bool have(const char *part) const { return status().value(QLatin1String(part)).toObject().value(QLatin1String("here")).toBool(); }
    QString version() const { return status().value(QLatin1String("version")).toString(); }

  signals:
    void changed();
};

class BusEmbedder : public Embedder
{
    Q_OBJECT
  public:
    explicit BusEmbedder(QObject *parent = nullptr);
    void ask(const QJsonArray &items, bool hurry, const Then &then) override;
    void warm() override;
    void rest() override;
    void fetch(bool pictures) override;
    QJsonObject status() const override { return m_status; }
    /** Ask again how it is; changed() when that's different */
    void refresh();

  private:
    Q_SLOT void remoteChanged();
    QJsonObject m_status;
    bool m_asking = false, m_again = false;
};
}
