#pragma once
// Quick Look's pages: image://page/<page>/<percent-encoded path>, one page
// of a PDF drawn at the size asked for, off the window's thread, by Zirah's
// safe reader (pdfpreview.h).
// What a file is and what's in it (FileOps.peek) is in quicklook.cpp too.
#include <QQuickAsyncImageProvider>

class PageProvider : public QQuickAsyncImageProvider
{
  public:
    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &requestedSize) override;
};
