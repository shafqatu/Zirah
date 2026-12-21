#pragma once
// Searchable text for scanned pages: Tesseract reads each page on this
// computer, and its words go into the PDF as invisible text exactly over the
// picture, so the page looks as scanned while words can be found, selected
// and copied. English comes with Zirah; other languages are packages the
// user adds (tesseract-ocr-<lang>).
#include <QByteArray>
#include <QList>
#include <QString>

#include <atomic>
#include <functional>

namespace scanocr
{
struct Page
{
    QString imagePath;
    int dpi = 300;
};
/**
 * A PDF of invisible text only, one page per picture, each page the picture's
 * size at its dpi (so it lies exactly over a PDF made from the same pictures).
 * progress(i) is called as page i starts. Empty with error set when it can't.
 */
QByteArray textLayer(const QList<Page> &pages, const QString &language, const std::function<void(int)> &progress,
                     const std::atomic<bool> *cancelled, QString *error);
/** Is Tesseract's data for this language installed? ("eng", "deu", "urd+eng", …) */
bool hasLanguage(const QString &language);
/** The languages to read a scan in: the person's Urdu or Pashto when they read
 *  them and Tesseract has them, then English ("urd+eng", "eng") */
QString readingLanguages();
}
