#pragma once
// The language a Zirah program speaks (docs/design.md, "Urdu and Pashto").
//
// Every program starts with this by itself (start(), run from QCoreApplication):
//   - its translation, /usr/share/zirah/translations/zirah_<language>.qm,
//     for the first of the person's languages (LANGUAGE, else LANG) that this
//     program speaks: translations/programs.txt names it only once ALL its
//     words are translated, so none is half in one language and half in
//     another. Until then it speaks English, read from the left;
//   - the letters Arabic script is drawn in, in every program: Nastaliq for
//     someone who reads Urdu, Naskh for others, or what Control Panel ›
//     Language & Region says (ZIRAH_LETTERS);
//   - windows turned round for a language read from the right (turner.h).
//
// The language is the session's: Control Panel changes it for the next sign-in.
#include <QDateTime>
#include <QString>

namespace zirah::language
{
/** What this program speaks: "en", "ur", "ps". */
QString current();
/** This program's windows are turned round. */
bool rightToLeft();
/** The person's first language is read from the right, whether or not this
 *  program speaks it yet. */
bool desktopRightToLeft();

/** A day or a time in the person's formats, as QLocale::toString() writes it
 *  ("dddd d MMMM"), with the names and the digits they use: Qt's Pashto names
 *  for the days of the week aren't the ones people say. */
QString date(const QDateTime &when, const QString &format, const QString &formats = {});
QString date(QDate day, const QString &format);
QString date(QTime time, const QString &format);
/** A day without its weekday or year, the short way the person's formats write
 *  one: "12 Dec", "12. Dez.", "Dec 12", "12月12日", "dec. 12."; or with its year:
 *  "12 Dec 2026", "2026年12月12日". QLocale has no such form, so it's their long
 *  one less those parts. The formats are Control Panel › Language & Region's
 *  (region.formats, at once), else LC_TIME. */
QString day(const QDateTime &when, bool withYear = false);
/** The first day of a span that ends in the same month, as the span writes it:
 *  "12" of "12–20 Dec", "12." of "12.–20. Dez."; the whole day where the month
 *  comes first ("Dec 12–Dec 20"). */
QString dayStart(const QDateTime &when);
/** The QLocale format day() writes with: "d MMM", "d. MMM", "MMM d", "M月d日". */
QString dayFormat(bool withYear = false);
/** Hours and minutes, as the person's clock shows them: their own choice
 *  (Control Panel › Language & Region, "24-hour clock"), else their formats'
 *  language's (clockrule.h): "14:05", "2:05 PM". */
QString clock(const QDateTime &when);
/** The person's clock is a 24-hour one. */
bool twentyFourHours();
/** The QLocale format clock() writes with ("HH:mm", "h:mm AP"), with seconds
 *  if asked; or the one for a choice ("auto", "24", "12") and formats
 *  ("de_DE.UTF-8", "" for LC_TIME's) given, as the shell has them. */
QString clockFormat(bool seconds = false);
QString clockFormat(const QString &hours, const QString &formats, bool leadingZero = true, bool seconds = false);
/** A whole number, or any text's digits, in the digits the person reads. */
QString number(qint64 n);
QString digits(QString text);
/** "4 Rajab 1448": the Islamic date, moved by `shift` days (the moon is seen
 *  on different days in different countries). */
QString islamicDate(QDate day, int shift = 0);

/** Run by QCoreApplication itself; nothing to call. */
void start();
/** The part for programs with windows (languagegui.cpp). */
void startWindows();
}
