// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// ferrix-vpn-run ID: one VPN of the kinds Ferrix doesn't set up by itself
// (WireGuard) or hand to OpenVPN: company gateways (gateway.cpp), IKEv2,
// L2TP with IPsec (strongSwan, xl2tpd, pppd) and SSTP (sstpc, pppd).
//
// It speaks OpenVPN's management language on /run/ferrix-security/vpn-ID.mgmt,
// so the security service (vpn.cpp) watches every kind the same way:
//   >STATE:time,CONNECTED|RECONNECTING|EXITING,why    >FATAL:why
//   >FERRIX:ASK,base64(json)    something for the person (the sign-in, a
//                               certificate, a page to sign in on)
//   >FERRIX:DONE                it isn't needed any more
//   >FERRIX:KEEP,base64(json)   remembered with the VPN (group, user name)
//   >FERRIX:SENDS,all|some,nets what goes through it, once known
// and is told: answer base64(json) | web base64(json) | hold release…
#include "tunnel.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QObject>
#include <QProcess>
#include <QSocketNotifier>
#include <QTimer>

class Runner : public QObject
{
    Q_OBJECT
public:
    explicit Runner(const QString &id, QObject *parent = nullptr);
    bool start();
    static void mark(int fd);   // this socket's packets are the tunnel's own
    void stop();      // SIGTERM: signs out, undoes the tunnel, ends

private:
    void line(const QByteArray &l);
    void tell(const QByteArray &l);
    void tell(const char *what, const QJsonObject &o);
    void state(const char *what, const QString &why = {});
    void fail(const QString &why);
    static QString said(const QString &words);   // the gateway half's and libopenconnect's words, in the person's language
    void quit();
    void ask(const QJsonObject &question);
    void answered(const QJsonObject &answer);
    void up(const tunnel::Settings &s);

    void startGateway();
    void gatewaySays();
    void freshAddress();
    void startIpsec();                    // IKEv2, and L2TP's IPsec
    void ipsecReady();
    void initiate();
    void startL2tp();
    void startSstp();
    bool startPpp(QProcess *p, const QString &program, const QStringList &args);
    QByteArray pppOptions(bool sstp) const;
    void listenForHook();                 // what strongSwan and pppd say through ferrix-vpn-hook
    void hook(const QJsonObject &o);
    void askPassword(const QString &error);
    void again(const QString &why, int ms);   // dropped: from the start, after a while
    void clear();                         // its programs and the tunnel
    bool markTunnel(const QByteArray &rules);
    void watchUplink();                   // the network under it: another one, and the gateway connects again
    static QByteArray uplink();
    QString c(const char *key) const { return m_cfg.value(QLatin1String(key)).toString(); }

    QString m_id, m_dir;
    QJsonObject m_cfg;
    QLocalServer m_server;
    QLocalSocket *m_client = nullptr;
    QByteArray m_in;
    QList<QByteArray> m_early;            // said before the service was listening
    QProcess m_gateway, m_charon, m_swanctl, m_ppp;
    int m_sock = -1;
    QSocketNotifier *m_notify = nullptr;
    int m_links = -1;
    QSocketNotifier *m_linksNotify = nullptr;
    QTimer m_again, m_settled;
    QByteArray m_uplink;
    int m_hook = -1;
    QSocketNotifier *m_hookNotify = nullptr;
    QString m_user, m_password;
    bool m_started = false, m_stopping = false, m_up = false, m_old = false, m_needsPassword = false, m_cancelled = false;
    int m_tries = 0;
    tunnel::Settings m_ipsec;             // gathered over strongSwan's several words
    QTimer m_gather;
    QByteArray m_pppWords, m_ikeWords;
};

// ferrix-vpn-hook: strongSwan's updown script and pppd's ip-up and ip-down
int runHook(int argc, char **argv);
