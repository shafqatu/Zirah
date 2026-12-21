#pragma once
// What a code holds, read on this computer (ZXing-C++ finds it, this says
// what it is). Codes are untrusted text from anyone (a sticker on a wall), so
// nothing here acts: it only describes, and the window offers what to do,
// each step on a yes:
//
//   wifi     WIFI:S:…;T:WPA;P:…;;        the top bar asks to join (password never shown)
//   url      https://…, http://…         the whole address first, with checks; Firefox on yes
//   contact  BEGIN:VCARD, MECARD:        Contacts opens with the card to check
//   event    BEGIN:VEVENT / VCALENDAR    Zirah Calendar opens with the event to check
//   phone    tel:   sms  sms:/SMSTO:   email  mailto:/MATMSG:
//   place    geo:lat,lon                 shown as a place; a map in Firefox on yes
//   secret   otpauth://                  hidden; copy only, never kept in clipboard history
//   barcode  EAN, UPC, Code 128 …        the number
//   text     anything else               shown, to copy
#include <QString>
#include <QVariantMap>

namespace Cam
{
namespace Codes
{
// text: the code's text; format: ZXing's name for the kind of code ("QRCode", "EAN-13" …)
QVariantMap describe(const QString &text, const QString &format = QStringLiteral("QRCode"));

// A web address's checks: {host, full, encrypted, lookAlike, spelled, shortLink, ok}
QVariantMap checkAddress(const QString &address);

// A MECARD turned into a vCard 3.0 (Contacts reads vCards)
QString mecardToVcard(const QString &mecard);
}
}
