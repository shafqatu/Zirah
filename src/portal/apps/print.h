#pragma once
// org.freedesktop.impl.portal.Print: store apps print through Zirah's one
// print sheet (src/common/print, canvas board PrintEmail), the same sheet
// Zirah's own apps show, in a window of its own (PrintWindow.qml).
//
//   PreparePrint   GTK apps ask for the settings before they make their pages:
//                  the sheet shows the paper and the layout and says the pages
//                  come later ("Lumen Photo makes its pages after you press
//                  Print"). The app gets GTK's settings and page setup for the
//                  paper and its turn, and a token; copies, both sides, pages
//                  on a sheet and ink stay here, under the token, and go to
//                  CUPS with the pages.
//   Print + token  the app's finished pages go straight to CUPS with those
//                  choices (or into the PDF it chose to save), no second question.
//   Print          without a token: the sheet with the real pages, drawn by
//                  Zirah's safe PDF reader (no network, no files but this one).
//
// Tokens last ten minutes and belong to the app that got them.
#include "appsportal.h"

#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QVariantMap>

class QDBusUnixFileDescriptor;

namespace portal
{
class PrintPortal : public QObject
{
    Q_OBJECT

  public:
    explicit PrintPortal(AppsContext *ctx, QObject *parent = nullptr);
    void preparePrint(const QDBusMessage &call, const QString &handle, const QString &appId, const QString &title,
                      const QVariantMap &settings, const QVariantMap &pageSetup, const QVariantMap &options);
    void print(const QDBusMessage &call, const QString &handle, const QString &appId, const QString &title,
               const QDBusUnixFileDescriptor &fd, const QVariantMap &options);
    /** The window with these properties (PrintWindow.qml), for --demo. */
    QQuickWindow *show(const QVariantMap &properties);

    /** GTK's print settings and page setup for the sheet's choices (both a{sv} of what GTK reads). */
    static QVariantMap gtkSettings(const QVariantMap &choices, const QString &printer);
    static QVariantMap gtkPageSetup(const QVariantMap &choices, const QVariantMap &margins);
    /** For --demo print: a made-up book's chapter ("Harbour Lights"), 12 pages; its path. */
    static QString sampleDocument();

  private:
    struct Prepared
    {
        QString appId;
        QVariantMap options;      // the sheet's choices
        QVariantMap save;         // Save as PDF: {folder, name}
        QDateTime until;
    };
    void forgetOld();
    AppsContext *m_ctx;
    QHash<uint, Prepared> m_prepared;
};
}
