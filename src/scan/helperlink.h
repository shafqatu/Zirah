#pragma once
// Zirah Scan's link to zirah-scan-helper, the small program that does
// everything scanning needs the network for. Zirah Scan takes in pictures
// from phones and scanners on the network, so AppArmor keeps it off the
// network entirely (zirah.scan); the helper runs under its own profile
// (zirah.scan-helper) and, in a developer's build, is started here as a
// child, on first use. They talk JSON, one object per line: commands to its
// stdin, events from its stdout (helper/helper.h).
// Sealed (src/seal), Zirah Scan starts no such program: the helper is a
// service of the session then (zirah-scan-helper.socket, one per connection),
// with the connection as its stdin and stdout.
//
// One helper serves the whole app (shared()); it ends when Zirah Scan does.
#include <QByteArray>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

class QLocalSocket;
class QProcess;

class HelperLink : public QObject
{
    Q_OBJECT

  public:
    static HelperLink *shared();
    // For tests: start this program (with these arguments) instead of the
    // installed helper; applies to helpers started after it
    static void setProgram(const QString &program, const QStringList &arguments = {});

    explicit HelperLink(QObject *parent = nullptr);
    ~HelperLink() override;

    // SANE's scanimage, run by the helper: argv[0] is "scanimage"; it may only
    // write under $XDG_RUNTIME_DIR/zirah-scan/, and env may only set
    // SANE_CONFIG_DIR (folders there, or /etc/sane.d), LC_ALL, LANG and
    // LANGUAGE. Returns the run's id; output, errorOutput and finished follow.
    int run(const QStringList &argv, const QVariantMap &env = {});
    void kill(int id);
    // The scanners ipp-usb serves for USB (localhost:60000–60009): usbScanners
    void probeUsb();
    // Phone scanning: phoneState, then phoneJoined, phonePage, phoneTime
    void phoneStart();
    void phoneStop();
    // A note on the phone: take page n again (label: what the phone calls it)
    void phoneAgain(int page, const QString &label = {});

  signals:
    void output(int id, const QByteArray &data);
    void errorOutput(int id, const QByteArray &data);
    // code: scanimage's exit code; -1 killed or crashed, -2 couldn't start
    // (error says why), -3 refused by the helper (error says why)
    void finished(int id, int code, const QString &error);
    // [{port, model}], sorted by port
    void usbScanners(const QVariantList &scanners);
    // state: "open" (info: url, network, expires), "untrusted" (network),
    // "error" (message) or "closed" (why: stopped, time, network, quit)
    void phoneState(const QString &state, const QVariantMap &info);
    void phoneJoined(const QString &agent);
    // A locked page: file is under $XDG_RUNTIME_DIR/zirah-scan/phone/;
    // again is the page it was taken again for (0 if none)
    void phonePage(int n, const QString &file, int again);
    // The door's new closing time (seconds since 1970): each page adds time
    void phoneTime(qint64 expires);
    // The helper couldn't start, or ended by itself
    void helperFailed(const QString &why);

  private:
    bool ensure();
    bool ensureService();
    void send(const QJsonObject &command);
    void readEvents();
    void event(const QJsonObject &e);
    void gone(const QString &why);

    QProcess *m_proc = nullptr;
    QLocalSocket *m_sock = nullptr;   // sealed: the helper's service
    QByteArray m_buf;
    int m_nextId = 1;
    QSet<int> m_running;
    bool m_phone = false;   // a phone-start is open or on its way
};
