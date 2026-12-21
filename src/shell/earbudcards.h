#pragma once
// The earbuds' cards on the desktop (src/earbuds/service): the case opens, a
// bud comes out, a battery runs low, and what went wrong. What the cards say
// comes from the service, over org.zirah.Earbuds; only the desktop gets them.
// Also: holding a bud where holding means Ask Professor opens his window.
//   ZIRAH_EARBUDS_SAMPLE=FILE  made-up cards, for pictures (client/earbuds.h)
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class EarbudCards : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // [{id, kind: case|line|out|low|elsewhere|silent|mic|nocase, pair: {…}, …}]
    Q_PROPERTY(QVariantList cards READ cards NOTIFY changed)

  public:
    explicit EarbudCards(QObject *parent = nullptr);
    QVariantList cards() const { return m_cards; }
    /** A card's button; it goes. @yes: the case card's switch */
    Q_INVOKABLE void act(const QString &id, const QString &action, bool yes = false);

  signals:
    void changed();

  private slots:
    void onCards();
    void onHeld();
    void onOwnerChanged(const QString &name, const QString &before, const QString &now);

  private:
    static bool genuine();
    void fetch();
    QVariantList m_cards;
    QTimer m_soon;
    bool m_sample = false;
};
