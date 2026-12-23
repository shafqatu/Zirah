#pragma once
// zirah-spelld's socket: $XDG_RUNTIME_DIR/zirah-spell/socket (zirah-spell.socket
// starts it; sealed apps are shown that folder, src/seal). One JSON object a
// line each way; an answer carries the question's "id".
//
//   {"op":"hello"}                          → {"on", "langs":[{code,name,state,pack}], "off":[{field,place}]}
//   {"op":"check","words":[…]}              → {"bad":[indexes of the wrong ones],
//                                              "unchecked":[[index, "ru"]…]: words no list of the
//                                              person's judges, and the language they look like (0.9.7)}
//   {"op":"suggest","word":w}               → {"words":[…], "in":["English (UK)", "Deutsch"]}
//   {"op":"add","word":w,"app":"Notes"}     → {"ok":true}
//   {"op":"off","field":f,"place":p,"off":b} → {"ok":true}   (Don't check spelling here)
//   Control Panel only:
//   {"op":"words"}                          → {"words":[{word,app,when}]}
//   {"op":"remove","word":w}                → {"ok":true}
//
// When the words, the languages or a field change, every connection hears
// {"op":"changed"} and asks again. With nobody connected for two minutes the
// service ends; the socket starts it again when it's needed.
#include "engine.h"
#include "words.h"

#include <QFileSystemWatcher>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QLocalServer>
#include <QTimer>

class QLocalSocket;

namespace zirah::spell
{

class Server : public QObject
{
    Q_OBJECT

public:
    /** config: ~/.config/zirah; home: the person's home; dictDir: hunspell's
     *  lists; catalog: the add-on catalog, whose language packs are the ones
     *  `check` may offer (Engine::setPacks). */
    Server(const QString &config, const QString &home, const QString &dictDir,
           const QString &catalog = QStringLiteral("/usr/share/zirah/addons"), QObject *parent = nullptr);
    ~Server() override;
    /** Takes systemd's socket (LISTEN_FDS) when there is one, else listens on path. */
    bool listen(const QString &path);
    /** Listens on a socket systemd handed over (fd 3; tests give their own). */
    bool listenHandedOver(int fd);
    /** For tests: how long nobody may be connected before it ends (0: never). */
    void setIdle(int ms);

    QJsonObject handle(const QJsonObject &question, bool controlPanel);

private:
    void readSettings();
    void readOff();
    void saveOff() const;
    void onConnection();
    void onReadable(QLocalSocket *s);
    void broadcast();
    bool isControlPanel(QLocalSocket *s) const;

    QString m_config, m_home;
    Engine m_engine;
    OwnWords m_words;
    bool m_on = true;
    QJsonArray m_off;      // [{field, place, since}]
    // Left alone at the end when it's systemd's socket (~Server): Qt's
    // QLocalServer removes the socket's file when it closes, and systemd's
    // then has no file, so no app reached us again until the next sign-in
    QLocalServer *m_server = new QLocalServer;
    bool m_activated = false;
    QList<QLocalSocket *> m_clients;
    bool m_broadcastSoon = false;
    QHash<QLocalSocket *, QByteArray> m_buffers;
    QFileSystemWatcher m_watcher;
    QTimer m_settingsTimer, m_syncTimer, m_idle;
    QByteArray m_shellJson;
};

}   // namespace zirah::spell
