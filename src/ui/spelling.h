#pragma once
// Spelling: what Control Panel › Language & Region shows of the spelling
// service (src/spell): the person's languages and whether each has a word
// list, "Words I added" (with the app each came from), and the fields where
// spelling was turned off. Removing words and turning fields back on is
// Control Panel's (the service checks who asks).
#include "spellclient.h"

#include <QObject>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class Spelling : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool on READ on NOTIFY changed)
    Q_PROPERTY(QVariantList languages READ languages NOTIFY changed)
    Q_PROPERTY(QVariantList offFields READ offFields NOTIFY changed)
    Q_PROPERTY(QVariantList words READ words NOTIFY wordsChanged)

public:
    explicit Spelling(QObject *parent = nullptr) : QObject(parent)
    {
        connect(SpellClient::instance(), &SpellClient::changed, this, [this] {
            emit changed();
            if (m_wantWords) loadWords();
        });
    }
    bool on() const { return SpellClient::instance()->on(); }
    QVariantList languages() const { return SpellClient::instance()->languages(); }
    QVariantList offFields() const { return SpellClient::instance()->offFields(); }
    QVariantList words() const { return m_words; }

    /** Ask again (the page opened) */
    Q_INVOKABLE void refresh() { SpellClient::instance()->refresh(); }
    /** Words I added, newest first (words follows) */
    Q_INVOKABLE void loadWords()
    {
        m_wantWords = true;
        SpellClient::instance()->words([this](const QVariantList &list) {
            QVariantList newest(list.crbegin(), list.crend());
            m_words = newest;
            emit wordsChanged();
        });
    }
    Q_INVOKABLE void remove(const QString &word) { SpellClient::instance()->remove(word); }
    Q_INVOKABLE void add(const QString &word) { SpellClient::instance()->add(word, QStringLiteral("Control Panel")); }
    /** What spelling these languages would have: kindsArrived({code: {kind, pack}}) */
    Q_INVOKABLE void askKinds(const QStringList &codes)
    {
        SpellClient::instance()->kinds(codes, [this](const QVariantList &list) {
            QVariantMap by;
            for (const QVariant &v : list) by.insert(v.toMap().value(QStringLiteral("code")).toString(), v);
            emit kindsArrived(by);
        });
    }
    Q_INVOKABLE void turnBackOn(const QString &field) { SpellClient::instance()->setOff(field, QString(), false); }

signals:
    void changed();
    void wordsChanged();
    void kindsArrived(const QVariantMap &kinds);

private:
    QVariantList m_words;
    bool m_wantWords = false;
};
