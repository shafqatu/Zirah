#pragma once
// Zirah for Mac, the desktop's side (src/mac/macd.h is the system's side):
// in Apple's virtual machine the shell connects to zirah-mac's
// /run/zirah-mac/session.sock, which lets in only the protected shell, and
//  - keeps the clipboard in step with the Mac's (text and pictures, both
//    ways; a copy marked secret never leaves: ClipboardWatch doesn't read it);
//  - copies files dropped onto the window from Finder into Downloads;
//  - sizes the screens again when the Mac's sharpness for the window changes,
//    and follows its light or dark when the Mac app is set to;
//  - tells the Mac app Zirah's look (its own windows wear it) and passes the
//    power menu's "Leave full screen" and "Pause Zirah".
// Elsewhere it does nothing: onMac stays false.
#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QJsonObject;
class QLocalSocket;
class QQmlEngine;
class QTimer;

class MacLink : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(MacLink)
    QML_SINGLETON
    /** Running in Zirah for Mac (Apple's virtual machine) */
    Q_PROPERTY(bool onMac READ onMac CONSTANT)
    /** The Mac app answers (it may be an older Zirah for Mac, or still starting) */
    Q_PROPERTY(bool connected READ connected NOTIFY changed)
    /** The Mac window fills its screen */
    Q_PROPERTY(bool fullScreen READ fullScreen NOTIFY changed)
public:
    // (no default: QML would make a default-constructible singleton itself, not through create())
    explicit MacLink(QObject *parent);
    /** The one link, made at the shell's start (main.cpp) */
    static MacLink *instance();
    static MacLink *create(QQmlEngine *, QJSEngine *);
    bool onMac() const { return m_onMac; }
    bool connected() const { return m_connected; }
    bool fullScreen() const { return m_fullScreen; }
    /** "pause" or "leaveFullScreen", from the power menu */
    Q_INVOKABLE void request(const QString &what);

signals:
    void changed();

private:
    void connectNow();
    void received(const QJsonObject &o);
    void send(const QJsonObject &o);
    void settings(const QJsonObject &o);
    void clipFromMac(const QJsonObject &o);
    void copiedHere(const QHash<QString, QByteArray> &data, bool secret);
    void dropped(const QJsonObject &o);
    void sendLook();

    bool m_onMac = false;
    bool m_connected = false;
    bool m_fullScreen = false;
    QLocalSocket *m_socket = nullptr;
    QTimer *m_retry = nullptr;
    double m_scale = 0;
    bool m_watching = false;
    QString m_lookSent;
};
