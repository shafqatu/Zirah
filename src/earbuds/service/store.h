#pragma once
// What Zirah remembers about each pair (~/.config/zirah/earbuds.json, only
// for this person: it holds the keys AirPods are recognised by): what the
// person chose here, the settings AirPods don't report and have to be told
// again, and how they were when last seen. Serial numbers are never kept.
#include <QHash>
#include <QJsonObject>
#include <QString>

namespace earbuds
{
struct Known {
    QString brand, key, name, model, number, firmware;
    QString identity, advert;       // the keys, in hexadecimal
    bool bySelf = false;            // connects when its case opens, without asking
    bool pause = true;              // pauses when a bud comes out
    bool headsetMode = false;       // the microphone the ordinary way
    bool hintedCase = false;        // "this computer can't see the case" was said once
    int micSide = -1, cycle = -1;   // told again at each connection
    int holdLeft = -1, holdRight = -1;
    int box = -1;                   // the case's charge, last seen
    qint64 boxAt = 0, lastHere = 0; // when, in seconds
};

class Store
{
  public:
    Store();
    /** @address in capitals */
    Known &pair(const QString &address) { return m_pairs[address]; }
    bool has(const QString &address) const { return m_pairs.contains(address); }
    void forget(const QString &address);
    const QHash<QString, Known> &all() const { return m_pairs; }
    void save();
    static QString path();

  private:
    QHash<QString, Known> m_pairs;
    QByteArray m_last;
};
}
