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
//   - later starts' requests (one window: common/instancesocket.h);
//   - the chat window (0.9.6, canvas boards AIWindow and AIWindowMore): files
//     of every kind read behind walls (filereader.h) and fitted to what the
//     model reads at once (fitting.h), the person's first name for the
//     greeting, writing an answer or a chat to a file, into Notes, or as a PDF
//     for the print sheet.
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
    // The person's first name, from their account ("" when it has none)
    Q_PROPERTY(QString firstName READ firstName CONSTANT)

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
    QString firstName() const;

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
    // kind "": files the professor can read; "model": .gguf model files (Add a model)
    Q_INVOKABLE QVariantList findFiles(const QString &kind = QString()) const;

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
    // Worked out with Calculator › Open in Calculator: the sums on the
    // Calculator's worksheet (plain sums only; the Calculator checks again)
    Q_INVOKABLE bool openInCalculator(const QStringList &sums) const;

    // ---- the chat window ----
    // What a file is before it's read: {ok, why, name, path, folder, kind, kindWord, bytes}
    Q_INVOKABLE QVariantMap lookFile(const QString &pathOrUrl) const;
    // Read files behind walls; fileRead(job, index, {ok, why, name, kind, kindWord, bytes,
    // parts, partWord, title, chars, pages}) for each, then filesRead(job)
    Q_INVOKABLE QString readFiles(const QStringList &pathsOrUrls);
    Q_INVOKABLE void cancelFiles(const QString &job);
    // What goes to the model from each file for one question, within room letters:
    // files [{name, parts, partWord}] → [{how: whole|parts|none, text, chars, total}]
    Q_INVOKABLE QVariantList fitFiles(const QVariantList &files, const QString &question, int room) const;
    // Folders to save in: [{id, label, path}] (Documents, Desktop, Downloads)
    Q_INVOKABLE QVariantList saveFolders() const;
    // Write text to a new file in a folder ("Name.md"; "Name 2.md" if it's taken): its path, or ""
    Q_INVOKABLE QString writeText(const QString &folder, const QString &name, const QString &text) const;
    // Documents › Professor, then opened in Notes: its path, or "" when it couldn't
    Q_INVOKABLE QString openInNotes(const QString &name, const QString &text) const;
    // Markdown laid out as a PDF on the print sheet's paper, for the sheet (its path, or "")
    Q_INVOKABLE QString printPdf(const QString &markdown, const QString &title, const QVariantMap &options) const;
    // A name for a file from a title: no slashes or marks the file system dislikes
    Q_INVOKABLE QString fileName(const QString &title) const;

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
    void fileRead(const QString &job, int index, const QVariantMap &result);
    void filesRead(const QString &job);

private:
    explicit AskApp(QObject *parent = nullptr);
    QString m_demo, m_fromApp;
    int m_next = 1;
    class FileReader *m_reader = nullptr;
};
