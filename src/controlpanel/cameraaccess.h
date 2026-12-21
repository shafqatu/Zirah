#pragma once
// Control Panel › Privacy › Camera: who may use the camera (canvas board
// "Camera in Privacy"). The answers live where each door keeps them:
//   - programs and Firefox (WirePlumber's Zirah hook asks; the shell keeps
//     "Always allow" in ~/.config/zirah/camera-access.json and follows changes here);
//   - Store apps (the camera portal's own list: xdg-desktop-portal's permission
//     store, table "devices", id "camera").
// Zirah's own camera parts don't ask at Standard; at Strict everything asks.
// Linux boxes never ask: Lockers' switch decides (refused at Strict).
#include <QObject>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class CameraAccess : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(CameraAccess)
    QML_SINGLETON
    // [{key, name, kind: zirah|program|store|box, answer: allow|ask|deny, sub}]
    Q_PROPERTY(QVariantList apps READ apps NOTIFY changed)

  public:
    explicit CameraAccess(QObject *parent = nullptr);
    QVariantList apps() const { return m_apps; }
    Q_INVOKABLE void refresh();
    // answer: allow | ask | deny
    Q_INVOKABLE void setAnswer(const QString &key, const QString &kind, const QString &answer);

  signals:
    void changed();

  private:
    QVariantList m_apps;
};
