#pragma once
// Remote access is on: the amber "On" beside it in the sidebar and on its
// tile at Home. Read from the security service's Status like the top bar's
// Remote light (src/shell/security.cpp), and never waited for: asked when
// Control Panel starts and each time the service says something changed,
// so a slow or missing service only leaves the mark off.
#include <QObject>
#include <QQmlEngine>
#include <QTimer>

class RemoteMark : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(RemoteMark)
    QML_SINGLETON
    Q_PROPERTY(bool on READ on NOTIFY changed)

  public:
    explicit RemoteMark(QObject *parent = nullptr);
    bool on() const { return m_on; }

  signals:
    void changed();

  private slots:
    void serviceChanged();

  private:
    void ask();
    QTimer m_soon;          // the service's Changed comes in bursts: one question for them
    bool m_on = false;
    bool m_asking = false;
    bool m_again = false;   // it changed again while asking: ask once more after
};
