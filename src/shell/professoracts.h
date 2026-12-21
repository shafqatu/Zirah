#pragma once
// What the professor does for the person (16 Dec 2026: "if the user ask it to
// do something it should just do it for users"). zirah-aid picks from the
// list AiClient sends (aiclient.cpp, suggestCatalog's settings and actions);
// this carries a pick out here in the person's own desktop, never as root,
// and gives back an Undo for anything that can be put back. Only this list:
// nothing the model writes is ever run.
//
//   set {key, value}         theme, dark, nightLight, reduceMotion, reduceTransparency,
//                            doNotDisturb, dockPosition, topBarSize, textSize, mute
//   page {id} · app {id}     open a Control Panel page or an app
//   volume {percent} · brightness {percent}
//   timer {minutes, name} · alarm {time "HH:MM", name}      Zirah Clocks
//   folder {name, place}     a new folder in a home folder (Undo: removed while empty)
//   openFolder {place} · screenshot · showDesktop · lock
//   power {id: restart | shutdown | logout}                  the shell's own question, once
//   block {id: "app's key|site"}   one place for one app, from his weekly report
//                            (src/report, the only asker; Undo: unblock, the same)
//
// Undo actions are the same kinds, plus timerDelete {id}, alarmDelete {id}
// and folderRemove {path}. The Ask Professor window asks through the shell's
// bus (org.zirah.Shell.ProfessorDo), so both do exactly the same.

#include <QObject>
#include <QVariantMap>
#include <functional>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;

class ProfessorActs : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Acts)
    QML_SINGLETON

  public:
    static ProfessorActs *instance();
    static ProfessorActs *create(QQmlEngine *, QJSEngine *);

    /** Carry one out; the result comes in done(ticket, {ok, said, sub, why, undo}). */
    Q_INVOKABLE QString run(const QVariantMap &action);
    /** The same, for a caller that waits (the bus). */
    void run(const QVariantMap &action, const std::function<void(const QVariantMap &)> &then);

    /** The conversation shared with the Ask Professor window (professorchat.h). */
    Q_INVOKABLE QVariantMap conversation() const;
    Q_INVOKABLE void saveConversation(const QVariantMap &c);
    /** Carry the conversation on in the window. */
    Q_INVOKABLE void openWindow();
    /** The comfort settings as they are now, for the model ("Theme Glass; Night light off; …"). */
    Q_INVOKABLE QString settingsNow() const;

  signals:
    void done(const QString &ticket, const QVariantMap &result);

  private:
    explicit ProfessorActs(QObject *parent = nullptr);
    int m_next = 1;
};
