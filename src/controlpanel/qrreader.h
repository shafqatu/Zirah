#pragma once
// QR codes read on this computer (Control Panel › Network › VPN › Scan a QR
// code; the canvas board "VPN"): from the camera's frames (Qt Multimedia's
// VideoOutput hands its videoSink here), from part of the screen, or from a
// picture file. Decoded by ZXing-C++ off the UI thread.
//
// Part of the screen goes through the xdg desktop portal's interactive
// Screenshot: Zirah's portal shows Zirah Screenshot's area picker, and the
// person drawing the area is the permission (Control Panel may not capture
// the screen itself: the compositor's capture socket is only for the shell,
// Screenshot and the portal). The portal's picture is read, then removed.
// Nothing is kept: no picture is saved, and the text goes straight to the
// page (NetExtras.readVpnText).
#include <QAtomicInt>
#include <QElapsedTimer>
#include <QImage>
#include <QObject>
#include <QPointer>
#include <QVariantList>
#include <QVariantMap>
#include <QVideoFrame>
#include <QVideoSink>
#include <QtQml/qqmlregistration.h>

class QrReader : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    // The camera's frames: VideoOutput's videoSink (null stops reading them)
    Q_PROPERTY(QVideoSink *videoSink READ videoSink WRITE setVideoSink NOTIFY videoSinkChanged)
    // Reading a picture, or waiting for the area to be drawn
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    // Why the last picture or area gave nothing (plain words), "" otherwise
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    // Camera frames looked at so far (the page shows it's trying)
    Q_PROPERTY(int framesRead READ framesRead NOTIFY framesReadChanged)

public:
    explicit QrReader(QObject *parent = nullptr);
    ~QrReader() override;

    QVideoSink *videoSink() const { return m_sink; }
    void setVideoSink(QVideoSink *sink);
    bool busy() const { return m_busy; }
    QString error() const { return m_error; }
    int framesRead() const { return m_framesRead; }

    // A picture file (a path or a file:// URL)
    Q_INVOKABLE void readFile(const QString &pathOrUrl);
    // Part of the screen, drawn by the person (the portal's area picker)
    Q_INVOKABLE void readScreenArea();
    // Forget the last error and read camera frames again after a find
    Q_INVOKABLE void reset();
    // Files the sheet can open, newest first, from Downloads, Documents,
    // Desktop and Pictures: [{path, name, folder}]. endings: [".conf", ".ovpn"]
    Q_INVOKABLE QVariantList findFiles(const QStringList &endings) const;

    // The decoding itself (any thread): the first QR code's text, "" if none
    static QString decode(const QImage &image);

signals:
    void videoSinkChanged();
    void busyChanged();
    void errorChanged();
    void framesReadChanged();
    // source: camera | screen | file
    void found(const QString &text, const QString &source);

private slots:
    void onFrame(const QVideoFrame &frame);
    void onPortalResponse(uint response, const QVariantMap &results);

private:
    void setBusy(bool b);
    void setError(const QString &e);
    void readImageFile(const QString &path, const QString &source, bool removeAfter);
    void stopWaitingForPortal();

    QPointer<QVideoSink> m_sink;
    QMetaObject::Connection m_frameConn;
    QAtomicInt m_decoding = 0;          // one camera frame at a time
    QElapsedTimer m_lastFrame;
    bool m_foundFromCamera = false;     // stop after the first find, until reset()
    int m_framesRead = 0;
    bool m_busy = false;
    QString m_error;
    QString m_portalHandle;              // the portal request we wait on
    int m_tokens = 0;
};
