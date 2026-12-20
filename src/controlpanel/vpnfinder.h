// SPDX-License-Identifier: GPL-3.0-or-later
// Finding out about a VPN before it's added (Control Panel › Network › VPN,
// the canvas board "Any VPN"):
//
//  - the kind behind an address your work gave you: ferrix-vpn-run --probe
//    asks the server each kind's first words, as you, sending nothing of yours
//  - files of every kind: .conf and .ovpn (NetExtras), .mobileconfig (iPhone
//    and Mac, signed ones too), .sswan (strongSwan), .p12, and a provider's
//    .zip with a file for each place, which becomes one VPN with many places
//  - where those places are: country and city from the file's name, their
//    spot on the map from the time zones' own list
//  - which is quickest from here (ferrix-vpn-run --ping), and a file that
//    just arrived in Downloads
#pragma once
#include <QElapsedTimer>
#include <QFileSystemWatcher>
#include <QHash>
#include <QJsonArray>
#include <QObject>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class VpnFinder : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool probing READ probing NOTIFY probingChanged)
    Q_PROPERTY(bool measuring READ measuring NOTIFY measuringChanged)

  public:
    explicit VpnFinder(QObject *parent = nullptr);
    bool probing() const { return m_probing; }
    bool measuring() const { return m_measuring > 0; }

    // {fileName, text, preview, error} as NetExtras.readVpnFile; for a .zip
    // with many files also {places: [groups], count, countries}; for a .p12
    // {fileName, p12 (base64)}
    Q_INVOKABLE QVariantMap read(const QString &path);
    // Adds the .zip just read as one VPN: {name, provider, place, user, password}
    Q_INVOKABLE void addPlaces(const QVariantMap &vpn, bool connectNow);
    // Files ({i, n, cc, city, host}) as places on the map: [{key, cc, country,
    // city, lat, lon, count, i, host}], each with one of its servers
    Q_INVOKABLE QVariantList group(const QVariantList &files) const;
    Q_INVOKABLE QString countryName(const QString &cc) const;

    Q_INVOKABLE void probe(const QString &address);      // → probed
    Q_INVOKABLE void stopProbe();
    Q_INVOKABLE void measure(const QStringList &hosts);  // → measured, as they answer
    // Tells of VPN files that arrive in Downloads from now on
    Q_INVOKABLE void watchDownloads(bool on);

    // "us-nyc-wg-301" → us, New York (static: the test reads it)
    static void whereIs(const QString &name, QString *cc, QString *city);
    // What differs from file to file taken out: templates and each file's own lines
    static void takeApart(const QString &text, QString *common, QStringList *own);

  signals:
    void probingChanged();
    void measuringChanged();
    void probed(const QVariantMap &result);
    void measured(const QVariantMap &ms);   // {host: milliseconds}
    void arrived(const QString &path);

  private:
    QVariantMap readZip(const QString &path);
    void lookAtDownloads();
    class QProcess *m_probe = nullptr;
    bool m_probing = false;
    int m_measuring = 0;
    QJsonArray m_templates, m_files;   // the .zip read last
    QString m_kind;
    QFileSystemWatcher *m_downloads = nullptr;
    QTimer m_settle;
    qint64 m_since = 0;
    QHash<QString, qint64> m_sizes;    // files arriving: told of once they stop growing
};
