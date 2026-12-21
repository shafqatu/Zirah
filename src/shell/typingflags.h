// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// The flag of each way to type (Typing.methods' "flag" and "tag": the top
// bar, the typing menu, the Ctrl+Space strip, Language & Region › Typing;
// the canvas board "KeyboardFlag", 21 Dec 2026). tests/tst_barlayout.cpp.
#include <QString>
#include <QVariantList>

namespace zirah::typingflags {

/** The country this computer is set to, as two small letters ("pk"), or "". */
QString hereCountry();
/** A way's flag as a country's two small letters, or "" (letters then). `here`: hereCountry(). */
QString flagFor(const QString &id, const QString &lang, const QString &here);
/** Each way's "flag", and a "tag" ("UR", "DV") where two share one. */
void addFlags(QVariantList &list, const QString &here = hereCountry());

}   // namespace zirah::typingflags
