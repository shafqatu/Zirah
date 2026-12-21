// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "phonedoor.h"
#include "trustednet.h"

#include <QHash>
#include <QHostAddress>
#include <QJsonObject>
#include <QObject>
#include <QTimer>

class QNetworkAccessManager;
class QProcess;
class QSocketNotifier;

// zirah-reader-scanhelper: Zirah Reader's way to the network. Zirah Reader opens
// documents from strangers, so AppArmor keeps it off the network entirely
// (zirah.reader); scanners (eSCL over HTTP through SANE's scanimage, USB ones
// served by ipp-usb on localhost) and phones sending pages need the network,
// so that part runs here, under its own profile (zirah.reader-scanhelper).
//
// Zirah Reader starts it and talks JSON, one object per line: commands on
// stdin, events on stdout. When stdin closes (Zirah Reader quit), it closes
// everything, deletes what phones sent, and exits.
//
// Commands
//   {"cmd":"run","id":N,"argv":["scanimage",…],"env":{"SANE_CONFIG_DIR":"…"}}
//       /usr/bin/scanimage only, writing only under $XDG_RUNTIME_DIR/zirah-reader/
//       (its working folder); env: SANE_CONFIG_DIR (folders there, or
//       /etc/sane.d), LC_ALL, LANG, LANGUAGE (scanargs.h)
//   {"cmd":"kill","id":N}
//   {"cmd":"probe-usb"}
//   {"cmd":"phone-start"}            a new code each time; an open one closes
//   {"cmd":"phone-stop"}
//   {"cmd":"phone-again","page":N[,"label":"Page 6"]}   a note on the phone
// Events
//   {"event":"hello","version":1}                        once, at start
//   {"event":"out"|"err","id":N,"data":"<base64>"}       scanimage's output, ≤ 64 KB each
//   {"event":"exit","id":N,"code":C[,"error":"…"]}       C: its exit code; -1 killed or
//                                                        crashed, -2 couldn't start, -3 refused
//   {"event":"usb","scanners":[{"port":60000,"model":"…"}]}
//   {"event":"phone","state":"open","url":"http://ADDR:PORT/p/TOKEN","network":"Home","expires":EPOCH}
//   {"event":"phone","state":"untrusted","network":"Station Wi-Fi"}
//   {"event":"phone","state":"error","message":"…"}
//   {"event":"phone","state":"closed","why":"stopped"|"time"|"network"}
//   {"event":"phone-joined","agent":"Pixel 8"|"A phone"|"A tablet"}
//   {"event":"phone-page","n":N,"file":"$XDG_RUNTIME_DIR/zirah-reader/phone/page-N.locked"[,"again":M]}
//       nonce (24 bytes) ‖ nacl.secretbox(photo): Zirah Reader opens it and deletes it
//   {"event":"phone-time","expires":EPOCH}               each page brings the door's time back to 10 minutes
//   {"event":"error","message":"…"}                      a command it couldn't read
class Helper : public QObject
{
    Q_OBJECT

public:
    // testAddress: serve phones there without asking the security service
    // (a loopback address only, for tests)
    explicit Helper(const QHostAddress &testAddress = {}, QObject *parent = nullptr);
    ~Helper() override;
    void start();

private:
    void readStdin();
    void command(const QJsonObject &c);
    void send(const QJsonObject &event);
    void quit();
    // run, kill
    void run(const QJsonObject &c);
    void kill(int id);
    QString runDir();
    // probe-usb
    void probeUsb();
    // phone-*
    void phoneStart();
    void phoneOpen(const NetworkInfo &net);
    void phoneStop(const QString &why);
    void recheckNetwork();
    QString phoneDir();

    QHostAddress m_testAddress;
    QSocketNotifier *m_stdin = nullptr;
    QByteArray m_in;
    bool m_skipLine = false;   // the rest of a line that was too long
    QHash<int, QProcess *> m_runs;
    QNetworkAccessManager *m_net = nullptr;
    PhoneDoor m_door;
    quint64 m_phoneAsk = 0;    // which phone-start a security service answer is for
    QString m_networkId, m_networkName;
    QTimer m_recheck;
};
