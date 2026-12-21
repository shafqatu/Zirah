#pragma once
// The one socket between the phone link's two halves (README.md): the
// bridge (D-Bus, BlueZ, obexd; unsealed) and the engine (everything that
// reads what phones send; behind zirah-seal). Frames are a 4-byte
// big-endian length and a JSON object; binary goes base64 inside it.
//
// bridge → engine
//   {t:"call", id, m, a:[…], who:"shell"|"own"|"lock"}  a D-Bus call the bridge let through
//   {t:"net", id, name, trusted, here, gateway}          the network now (from the security service)
//   {t:"bt", e:"devices", list:[{address, name, paired, connected, apple}],
//    adapter:{present, name, on, visible, notes}}        {} until BlueZ answered (bridge/bluez.h)
//   {t:"gatt", dev, ch:"ns"|"ds", b}                     an ANCS notification's bytes
//   {t:"ancs", dev, e:"ready"|"gone"}
//   {t:"map", dev, e:"ready"|"gone"|"message"|"pushed"|"failed", file?, handle?, id?}
//   {t:"clip", text}                                     copied here (from the shell; never secret)
// engine → bridge
//   {t:"reply", id, r} | {t:"err", id, msg}
//   {t:"sig", s:"Changed"|"Cards"}
//   {t:"gatt-write", dev, b}                             to ANCS's control point
//   {t:"map-push", dev, file, id}                        a bMessage in the obex folder
//   {t:"bt", e:"visible", secs} | {t:"bt", e:"forget", dev} | {t:"bt", e:"refresh"}
//   {t:"door", e:"hotspot", on, network} | {t:"door", e:"here", secs}
#include <QByteArray>
#include <QJsonObject>
#include <QObject>
#include <QLocalSocket>
#include <QPointer>



namespace phone
{
constexpr qsizetype kMaxFrame = 48 * 1024 * 1024;

class FrameLink : public QObject
{
    Q_OBJECT
  public:
    /** Takes the socket (it becomes this object's child). */
    explicit FrameLink(QLocalSocket *socket, QObject *parent = nullptr);
    void send(const QJsonObject &frame);
    bool connected() const;
    QLocalSocket *socket() const { return m_socket; }

  signals:
    void frame(const QJsonObject &frame);
    void closed();

  private:
    void readMore();
    QPointer<QLocalSocket> m_socket;
    QByteArray m_buf;
};
}
