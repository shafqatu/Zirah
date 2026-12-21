#pragma once
// Ask Professor's own work for QML, as the singleton Ask (the assistant itself is
// the singleton Ai, src/common/aiclient.h; kept answers are AiHistory):
//
//   - what the person hands the assistant: a dropped text file (text, Markdown
//     or code, up to 1 MB, read here and nowhere else) or the selected text
//     (the primary selection, read once this window has the keyboard, which is
//     when Wayland lets an app read it; the clipboard when nothing is
//     selected), each cut to what the model can read at once;
//   - opening what a suggestion names: a Control Panel page or an app, started
//     the way the launcher starts apps (common/opener.h);
//   - the few comfort settings a suggestion may change, after the confirm box,
//     the way Control Panel changes them (the shell, org.zirah.Shell on the
//     session bus; none needs an administrator);
//   - later starts' requests (one window: common/instancesocket.h).
#include <QObject>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QQmlEngine;
class QJSEngine;

class AskApp : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Ask)
    QML_SINGLETON
    // Characters of handed text one question may carry (the models read 8192
    // tokens at once, the instructions and the answer included)
    Q_PROPERTY(int handLimit READ handLimit CONSTANT)
    // Pictures (--demo STEP with ZIRAH_AI_SAMPLE): the step to stage, else ""
    Q_PROPERTY(QString demo READ demo CONSTANT)
    // The app the selected text came from ("Notes"), from --from or the shell
    Q_PROPERTY(QString fromApp READ fromApp NOTIFY fromAppChanged)

public:
    static AskApp *instance();
    static AskApp *create(QQmlEngine *, QJSEngine *);

    static constexpr int kHandLimit = 16000;
    static constexpr qint64 kFileLimit = 1024 * 1024;
    int handLimit() const { return kHandLimit; }
    QString demo() const { return m_demo; }
    void setDemo(const QString &step) { m_demo = step; }
    QString fromApp() const { return m_fromApp; }
    void setFromApp(const QString &name);

    // A file to hand over (a path or a file:// URL), cut to `room` characters:
    // {ok, why, kind: "file", label, size (characters), bytes, folder, text, cut}
    Q_INVOKABLE QVariantMap readFile(const QString &pathOrUrl, int room) const;
    // What a drag carries, before it's dropped: {name, bytes, folder, why}
    Q_INVOKABLE QVariantMap peekFile(const QString &pathOrUrl) const;
    // The selected text (or, with nothing selected, what was copied), cut to
    // `room`: {ok, why, kind: "text", label, size, text, cut, from: selection|clipboard}
    Q_INVOKABLE QVariantMap selection(int room) const;
    // Text files to hand over, newest first: Documents, Downloads, the Desktop
    // (and one level of folders in them): [{path, name, folder, bytes, when}]
    Q_INVOKABLE QVariantList findFiles() const;

    // What a suggestion does (each only after the person's click)
    Q_INVOKABLE bool openPage(const QString &id) const;
    Q_INVOKABLE bool openApp(const QString &id) const;
    // One thing from the professor's list, done by the desktop exactly as from
    // his card (org.zirah.Shell.ProfessorDo, src/shell/professoracts.h): the
    // result comes in professorDone(ticket, {ok, said, sub, why, undo})
    Q_INVOKABLE QString professorDo(const QVariantMap &action);
    // The conversation shared with his card (professorchat.h)
    Q_INVOKABLE QVariantMap conversation() const;
    Q_INVOKABLE void saveConversation(const QVariantMap &c) const;
    // Zirah Help at a page, and Show me (the desktop's)
    Q_INVOKABLE void openHelp(const QString &page) const;
    Q_INVOKABLE void showMe(const QString &page) const;

    // The professor's pictures (kept in the runtime folder until saved):
    // Save puts a copy in Pictures › Professor, named after what was asked,
    // and returns its path ("" if it couldn't); Open in Paint saves first,
    // then opens that copy in Zirah Paint; Copy puts the picture on the clipboard
    Q_INVOKABLE QString savePicture(const QString &url, const QString &subject) const;
    Q_INVOKABLE bool openInPaint(const QString &path) const;
    Q_INVOKABLE bool copyPicture(const QString &url) const;
    Q_INVOKABLE void showInFiles(const QString &path) const;

    // Words for sizes: "214 characters", "3 KB"
    Q_INVOKABLE QString chars(int n) const;
    Q_INVOKABLE QString bytes(double n) const;

    // A later start's arguments (main.cpp passes them on)
    void handle(const QStringList &args);

signals:
    // {question, selection: bool, history: bool, stop: bool, carryOn: bool}
    void request(const QVariantMap &what);
    void professorDone(const QString &ticket, const QVariantMap &result);
    void fromAppChanged();

private:
    explicit AskApp(QObject *parent = nullptr);
    QString m_demo, m_fromApp;
    int m_next = 1;
};
