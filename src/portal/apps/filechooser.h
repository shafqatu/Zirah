#pragma once
// org.freedesktop.impl.portal.FileChooser: Open and Save, drawn as Files.
//
// The window (Picker.qml) is Files' own pieces: its folder model, places and
// drives (FileOps), its list and icons. The app's filters fade what they
// don't take (as macOS does), so a folder looks the same in every app; the
// app's extra questions (choices) sit beside the buttons. What comes back is
// file:// addresses; xdg-desktop-portal hands a sandboxed app only those
// files (the document portal), nothing else of the folder.
//
// Each app starts in the folder it was last in (or the one it names); that is
// kept in ~/.config/Zirah/file-picker.conf.
#include "appsportal.h"

#include <QObject>
#include <QVariantMap>

namespace portal
{
class FileChooserPortal : public QObject
{
    Q_OBJECT

  public:
    enum Mode { Open, Save, SaveMany };
    explicit FileChooserPortal(AppsContext *ctx, QObject *parent = nullptr);
    void request(Mode mode, const QDBusMessage &call, const QString &handle, const QString &appId, const QString &title,
                 const QVariantMap &options);
    /** The window with these properties (Picker.qml), for --demo. */
    QQuickWindow *show(const QVariantMap &properties);

  private:
    AppsContext *m_ctx;
};
}
