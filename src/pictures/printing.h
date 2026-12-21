#pragma once
// Printing pictures: the pictures laid out on the paper as asked (fill the
// page, fit with margins, 15 cm across, two or four on a page, a contact
// sheet), drawn into a PDF. Zirah's one print sheet (src/common/print) shows
// that PDF's pages, drawn by the safe PDF reader, and hands it to CUPS; so
// what's shown is what comes out. The sheet's preview uses pictures made
// smaller (quick); the PDF that's printed has them whole.
#include <QStringList>
#include <QVariantMap>

namespace Pictures
{
// Options: paper ("A4", "Letter", "A5", "Photo10x15", "Photo13x18"), landscape, layout
// ("fill", "fit", "real", "two", "four", "contact"), edge (no white border).
// Writes the PDF to `out`; "" when done, else a message.
QString writePrintPdf(const QStringList &paths, const QVariantMap &options, bool full, const QString &out);
int pagesFor(int pictures, const QString &layout);
}
