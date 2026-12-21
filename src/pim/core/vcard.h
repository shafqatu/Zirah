#pragma once
// vCard (2.1, 3.0 and 4.0) and contacts CSV (Google's and Outlook's) for
// Zirah Contacts: Zirah's own code, no KDE library.
//
// A card is kept as the text the server sent. Changing it rewrites only the
// lines Zirah shows (names, addresses, phones, e-mail, company, birthday,
// notes, web pages, picture); every other line, including other apps' X-
// lines, stays as it was. Pictures inside cards are decoded here, never
// fetched from a link.
#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

namespace pim::vcard
{
/**
 * A card as the apps see it:
 * {uid, name (shown), given, family, middle, prefix, suffix, nickname, org,
 *  department, title, note, birthday ("yyyy-MM-dd" or "--MM-dd"), emails
 *  [{label, value, pref}], phones [...], addresses [{label, value}], urls
 *  [...], categories [..], hasPhoto, version}
 */
QJsonObject read(const QByteArray &vcf);
/** The picture's bytes (as stored, PNG/JPEG/…); empty when none or only a link. */
QByteArray photoOf(const QByteArray &vcf);
/** One BEGIN:VCARD…END:VCARD per card, from a file that may hold many (5000 at most). */
QList<QByteArray> split(const QByteArray &file);
/** A new card from fields; version "3.0" (CardDAV servers, Google) or "4.0". */
QByteArray make(const QJsonObject &fields, const QByteArray &photo, const QString &version, QString *uid);
/**
 * The card with the fields given changed (keys missing from `fields` stay).
 * photo: null QByteArray keeps it, empty removes it.
 */
QByteArray edit(const QByteArray &vcf, const QJsonObject &fields, const QByteArray &photo, bool setPhoto);
/** The same card written as another version (export for older phones), with or without its picture. */
QByteArray convert(const QByteArray &vcf, const QString &version, bool withPhoto);
QString uidOf(const QByteArray &vcf);
/** The name to sort by: family name first, then given; or the shown name. */
QString sortKey(const QJsonObject &card);
/** Lower-case addresses, and phone numbers as their last 9 digits, for finding the same person twice. */
QStringList matchKeys(const QJsonObject &card);
/** Initials for a picture-less card ("SL"). */
QString initials(const QJsonObject &card);

// ---- CSV --------------------------------------------------------------------------------------
/** Cards (as fields for make()) from a CSV file of Google, Outlook or similar columns. */
QList<QJsonObject> fromCsv(const QByteArray &csv, QString *error);
/** Cards as CSV in Google's columns (which Outlook and most programs read). */
QByteArray toCsv(const QList<QJsonObject> &cards);
}
