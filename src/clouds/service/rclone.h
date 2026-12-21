#pragma once
// rclone, the engine (Zirah's own build: /usr/libexec/zirah/zirah-rclone,
// scripts/build-rclone.sh), run as one `rclone rcd` per person and asked
// everything over its remote-control API on a Unix socket only this person
// can open ($XDG_RUNTIME_DIR/zirah-clouds/rc.sock, in a 0700 folder; no
// TCP port, no web page).
//
// Its settings file (sign-in tokens) is encrypted with a key from the
// keyring; rclone reads the key once from its standard input when it starts
// (never from the command line, the environment or a file).
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QString>

#include <functional>

class Rclone : public QObject
{
    Q_OBJECT
  public:
    explicit Rclone(QObject *parent = nullptr);
    ~Rclone() override;

    /** The program: ZIRAH_RCLONE, else /usr/libexec/zirah/zirah-rclone. */
    static QString program();
    static bool present();
    /** "1.76.0-zirah", or "" when it isn't there. Blocks briefly. */
    static QString version();
    static QString configPath();

    /**
     * A new, empty settings file encrypted with `key` (once, before the
     * first start). Blocks up to 30 s. False with words in `error`.
     */
    static bool makeEncryptedConfig(const QByteArray &key, QString *error);

    void start(const QByteArray &key);
    void stop();
    bool running() const { return m_ready; }
    QString lastError() const { return m_error; }

    using Answer = std::function<void(const QJsonObject &out, const QString &error)>;
    /** One call (e.g. "mount/mount"); the answer comes on the event loop. */
    void call(const QString &path, const QJsonObject &params, Answer answer, int timeoutMs = 120000);
    /** The same, waiting for the answer (only before the event loop runs, and in tests). */
    QJsonObject callNow(const QString &path, const QJsonObject &params, QString *error, int timeoutMs = 30000);

  signals:
    void ready();
    void stopped(const QString &why);

  private:
    void checkReady();
    QProcess m_proc;
    QString m_socket;
    QString m_error;
    bool m_ready = false;
    bool m_stopping = false;
    int m_tries = 0;
};
