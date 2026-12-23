#pragma once
// Each Lockers box's own keyring, on its own bus (0.9.7, "Its own keyring").
//
// A box has no way to the person's session bus. zirah-box-doors (src/lockers,
// boxdoors.cpp) starts a session bus for each running box instead, whose
// socket only that box has, and asks the keyring to answer there
// (org.zirah.Keyring OpenBoxBus, only from zirah-box-doors itself). The
// keyring connects to it and serves a SecretService in box mode
// (secretservice.h): the apps in that box find a Secret Service as on any
// desktop, and see only their box's keyring. When the box stops, its bus
// goes and so does this.
#include "secretservice.h"

#include <QObject>
#include <QString>

#include <functional>
#include <map>
#include <memory>

namespace keyring
{
/** Told when one box's bus goes away (libdbus's Disconnected, on that connection only). */
class BoxBusWatch : public QObject
{
    Q_OBJECT

  public:
    BoxBusWatch(std::function<void()> gone, QObject *parent = nullptr) : QObject(parent), m_gone(std::move(gone)) {}

  public slots:
    void disconnected() { m_gone(); }

  private:
    std::function<void()> m_gone;
};

class BoxCompartments : public QObject
{
    Q_OBJECT

  public:
    explicit BoxCompartments(Broker &broker, QObject *parent = nullptr);
    ~BoxCompartments() override;

    /**
     * Answer as the Secret Service on the bus of the box `box`, at `address`:
     * unix:path=$XDG_RUNTIME_DIR/zirah-box-doors/<box>.<number>/bus, the
     * person's own socket there (nowhere else). A box's earlier bus is let
     * go. false and why not, in plain words.
     */
    bool open(const QString &box, const QString &address, QString *why);
    void close(const QString &box);
    bool isOpen(const QString &box) const { return m_open.count(box) > 0; }

    /** The address is one zirah-box-doors makes for that box (only the form; open() checks the socket too). */
    static bool plainAddress(const QString &box, const QString &address, uint uid, QString *socketPath);

  private:
    struct Compartment
    {
        QString connection;
        std::unique_ptr<SecretService> service;
        std::unique_ptr<BoxBusWatch> watch;
    };
    void gone(const QString &connection);

    Broker &m_broker;
    std::map<QString, Compartment> m_open;
    int m_next = 1;
};
}
