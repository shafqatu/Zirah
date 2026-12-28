#pragma once
// What the printer box's programs share: running things as its system
// account (Podman, dpkg-deb), its record (box.json), and the key a printer's
// maker and model make (as Control Panel's keyOf makes it).
#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <functional>
#include <sys/types.h>

class QProcess;

namespace printbox
{
struct Account
{
    bool ok = false;
    uid_t uid = 0;
    gid_t gid = 0;
};
/** The system account zirah-printbox (made by systemd-sysusers) */
Account account();
/** The account's runtime folder, /run/user/<uid>: Podman's state while the box
 * runs. There, because pasta (the box's network) may open the box's network
 * namespace only under /run/user/<uid>/ (Debian's AppArmor profile for it,
 * abstractions/pasta). walls() makes it, as root, before the box starts. */
QString runtimeDir();

struct Ran
{
    int code = -1;
    QByteArray out, err;
};
/** Runs a program and waits (timeoutMs < 0: as long as it takes). asAccount: as
 *  zirah-printbox, with its home, its runtime folder and Zirah's Podman settings
 *  for the box; otherwise as whoever runs this. onLine: each line of its output
 *  as it comes (then out stays empty). */
Ran run(const QString &program, const QStringList &args, int timeoutMs = 120000, bool asAccount = false,
        const std::function<void(const QByteArray &)> &onLine = {});
/** podman, as the account */
Ran podman(const QStringList &args, int timeoutMs = 120000, const std::function<void(const QByteArray &)> &onLine = {});
/** Sets up a QProcess to run as the account (dpkg-deb reading a maker's file) */
void asAccount(QProcess &p);
/** The last few lines of a program's words, for an error */
QString lastWords(const QByteArray &text, int lines = 2);

/** box.json: {made, updated, checked, scanning, i386, sizeBytes, drivers: […], printers: […]} */
QJsonObject loadRecord();
bool saveRecord(const QJsonObject &o);
/** drivers.tsv, written from the box's own list of printer descriptions */
bool saveDrivers(const QList<QStringList> &rows);

/** A printer's maker and model as one key ("Brother", "HL-L2300D series" → "brother|hll2300d") */
QString keyOf(const QString &mfg, const QString &mdl);
/** "Brother HL-L2300D series": the first word is the maker */
QString keyOfName(const QString &makeAndModel);

/** This computer's chip, in dpkg's words (amd64, arm64) */
QString hostChip();
/** A queue name CUPS takes (letters, digits, - and _) */
QString queueName(const QString &title);
}
