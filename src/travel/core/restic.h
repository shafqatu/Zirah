#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// restic for the trip's own store: started here, its password handed over on
// its standard input (never an argument or the environment, which every
// program of yours can read), its answers read as they come.
#include <QByteArray>
#include <QJsonObject>
#include <QMap>
#include <QString>
#include <QStringList>

#include <functional>

namespace travel
{
/** Where the sealed store is, as restic is told. */
struct Store
{
    QString repository;              // "/media/ana/Blue/Zirah Travel/<id>", "sftp:ana@desk:/…", "rclone:drive:…"
    QStringList options;             // SSH without questions
    QMap<QString, QString> env;      // rclone's settings
    QByteArray folder;               // on a drive: the store's folder (its cached pages are let go before comparing)
    bool local() const { return !folder.isEmpty(); }
};

struct Run
{
    int code = -1;                   // restic's exit code; -1 it couldn't start, -2 stopped
    QString errors;                  // what it wrote to stderr
    bool ok() const { return code == 0; }
};

class Restic
{
  public:
    Restic(Store store, QByteArray password) : m_store(std::move(store)), m_password(std::move(password)) {}
    ~Restic();
    std::function<bool()> stop;      // asked often; true ends restic at once

    /** Its bytes as they come (a dump), or its lines of JSON (--json). */
    Run run(const QStringList &args, const std::function<bool(const char *, qint64)> &onBytes);
    Run lines(const QStringList &args, const std::function<void(const QJsonObject &)> &onLine = {});

    const Store &store() const { return m_store; }
    const QByteArray &password() const { return m_password; }
    static QString program();        // ZIRAH_RESTIC, for tests

    /** Why, for people; `kind`: password, missing, full, unreachable, damaged, stopped, other. */
    static QString explain(const Run &r, QString *kind = nullptr);

  private:
    Store m_store;
    QByteArray m_password;
};
}
