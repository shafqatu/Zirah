#pragma once
// Zirah Remote for work: files dropped on the app's window, the shell's side
// (src/remote/CONTRACT.md "Clipboard pictures and dropped files"). For each
// person let in to see and use whose app sends files ("files"), the file
// keeper zirah-remote-files (src/remotedesktop/fileshelper.cpp), with:
//
//   fd 3  its end of a socket the line has the other end of ("files", passed
//         with SCM_RIGHTS): the files, one at a time
//   fd 4  a line to the shell (a SOCK_SEQPACKET pair: a kind, a space and JSON)
//   fd 5  the one folder it may write in: Downloads › From <computer>, made
//         here (and taken away again at the end if nothing came)
//
// The shell decides about each file: not while this Zirah is locked, and one
// coming when it locks stops (it looks every second while one comes). A
// notification says what came and opens the folder. The keeper takes nothing
// away; the shell takes away its hidden files that didn't come whole
// (.zirah-remote-<its tag>-….part, by the folder's descriptor), and at the
// end the folder too if it made it and nothing's in it. Parts a keeper or a
// shell that ended badly left behind go a day later: at the first
// connection with files after the shell started (remotechecks.h).
//
//   from it   may {"n", "name", "size"}   got {"n", "name", "size"}
//             drop {"n", "part"}   bye {"why"}
//   to it     ok {"n"} | no {"n", "why"}   cancel {"n", "why"}   stop {}
#include <QElapsedTimer>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>

class QProcess;
class QSocketNotifier;
class QTimer;

class RemoteFiles : public QObject
{
    Q_OBJECT
public:
    static RemoteFiles *instance();

    // Connection `id` is live in see and use and its app sends files: the
    // keeper, with `fd` (its end of the line's socket, taken here);
    // `computer` the app's computer's name, as it's shown. False when it
    // can't be (no Downloads, no keeper): the line isn't told then
    bool start(const QString &id, int fd, const QString &computer);
    void ended(const QString &id);

    // The folder's name for files from `computer` (one level, never hidden,
    // nothing of a path in it). Public for the tests
    static QString folderName(const QString &computer);
    // The computer's name as the app gave it, made one to show: never a path,
    // no control characters, at most 64 letters; empty when it gave none
    static QString plainComputer(const QString &computer);
    // A size as the shell and Files say it elsewhere: "38 MB", "4.2 MB"
    static QString sizeText(qint64 bytes);

signals:
    // Files that came together, once they're here (for the company's log:
    // how many and how big, never their names)
    void came(const QString &id, int count, qint64 bytes);

private:
    explicit RemoteFiles(QObject *parent) : QObject(parent) {}
    struct Keeper {
        QProcess *process = nullptr;
        int control = -1;
        QSocketNotifier *notifier = nullptr;
        QString computer, folder;   // the folder's path (to show and open it)
        QString folderKey;          // m_folders
        int down = -1, dir = -1;    // Downloads and the folder (O_PATH)
        QByteArray name;            // the folder's name in Downloads
        QByteArray tag;             // in the keeper's hidden files' names
        qint64 busy = 0;            // the file that's coming (the shell said ok), 0 none
        bool cancelled = false;     // and it was told to stop (locked)
        QStringList gotNames;       // the first three, for the notification
        int gotCount = 0;
        qint64 gotBytes = 0;
        QElapsedTimer since;        // since the first of those
        QTimer *tell = nullptr;     // the notification, once files stop coming for a moment
    };
    struct Folder {
        int users = 0;
        bool made = false;          // made for a connection: taken away at the end if empty
    };
    void fromKeeper(const QString &id);
    void send(Keeper &k, const char *kind, const QJsonObject &body);
    void notify(const QString &id);
    void gone(const QString &id, const QString &why);
    void watchLock();
    static void tidy(Keeper k, bool lastOne, bool made);
    QHash<QString, Keeper> m_keepers;
    QHash<QString, Folder> m_folders;   // by device and inode: two connections from one computer share one
    QHash<uint, QString> m_notes;   // its notifications: the folder each opens
    QTimer *m_lock = nullptr;       // looks at the lock while a file comes
    bool m_listening = false;
    bool m_swept = false;   // parts left behind, looked for (once a shell)
};
