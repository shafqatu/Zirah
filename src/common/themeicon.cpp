#include "themeicon.h"

#include <QFileInfo>
#include <QIcon>
#include <QMutex>
#include <QUrl>

namespace zirah
{
QMutex &iconThemes()
{
    static QMutex one;
    return one;
}

ThemeIconProvider::ThemeIconProvider() : QQuickImageProvider(QQuickImageProvider::Pixmap) {}

QPixmap ThemeIconProvider::requestPixmap(const QString &rawId, QSize *size, const QSize &requestedSize)
{
    // One at a time: Qt's icon themes may only be asked from one thread at once, and QML asks
    // from two (a picture with "asynchronous" from its reader, any other from the window's own).
    // At the same moment Qt can crash: most likely what killed the desktop at one sign-in (18 Dec 2026).
    const QMutexLocker locked(&iconThemes());
    const QString id = QUrl::fromPercentEncoding(rawId.toUtf8());
    const int px = requestedSize.width() > 0 ? requestedSize.width() : 64;
    QIcon icon;
    if (id.startsWith(u'/')) {
        if (QFileInfo(id).isFile()) icon = QIcon(id);
    } else if (!id.isEmpty()) {
        icon = QIcon::fromTheme(id);
        if (icon.isNull() && id.contains(u'.'))   // org.example.Foo -> foo
            icon = QIcon::fromTheme(id.section(u'.', -1).toLower());
    }
    if (icon.isNull()) icon = QIcon::fromTheme(QStringLiteral("application-x-executable"));
    QPixmap pm = icon.isNull() ? QPixmap() : icon.pixmap(QSize(px, px));   // null: the caller draws its own
    if (size) *size = pm.size();
    return pm;
}
}
