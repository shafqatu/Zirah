#pragma once
// Zirah Help's own work for QML, as the singleton Help: what a start asks for
// (F1 in an app, a question mark in Control Panel, "Back to Help" on the guide's
// card), and handing "Show me on my screen", the tour and a question for the
// professor to the shell (org.zirah.Shell on the session bus). Help itself
// changes nothing, and keeps no list of what was looked up.
#include <QObject>
#include <QStringList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QQmlEngine;
class QJSEngine;

class HelpApp : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Help)
    QML_SINGLETON
public:
    static HelpApp *instance();
    static HelpApp *create(QQmlEngine *, QJSEngine *);

    // The professor's pen goes round the place of this page's step (GuideHost.qml).
    // False when the shell isn't there to do it
    Q_INVOKABLE bool showMe(const QString &page, int step) const;
    Q_INVOKABLE bool startTour() const;
    Q_INVOKABLE bool askProfessor(const QString &question) const;
    // An app as the pictures show it: {name, icon}
    Q_INVOKABLE QVariantMap app(const QString &id) const;
    // Problem reports (src/problems): on while this Zirah has a report server; the
    // crash page then offers "Report it", which opens the report window
    Q_PROPERTY(bool reports READ reports CONSTANT)
    bool reports() const;
    Q_INVOKABLE bool reportProblem() const;

    void handle(const QStringList &args) { m_about = args.value(0); emit request(m_about); }
    // What the first start asked for (the window reads it once)
    Q_INVOKABLE QString about() const { return m_about; }

signals:
    // "" Help's first page · "app:org.zirah.Files" · "page:displays" · "find:printer"
    // (a page's id, else words)
    void request(const QString &about);

private:
    explicit HelpApp(QObject *parent = nullptr) : QObject(parent) {}
    QString m_about;
};
