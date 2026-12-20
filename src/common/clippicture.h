#pragma once
// The picture on the clipboard with its see-through parts. Between two apps
// QMimeData::imageData() can come through a kind of picture that has none
// (BMP): a window's screenshot then got a black edge where its shadow was
// (Whiteboard, 20 Dec 2026). The PNG is asked for by name first; a copy made
// in this same app has none and comes as it is.
#include <QImage>
#include <QMimeData>

namespace ferrix
{
inline QImage clipboardPicture(const QMimeData *mime)
{
    if (!mime) return {};
    const QImage png = QImage::fromData(mime->data(QStringLiteral("image/png")), "PNG");
    return png.isNull() ? qvariant_cast<QImage>(mime->imageData()) : png;
}
}
