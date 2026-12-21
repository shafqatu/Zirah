#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// A time said in the person's own words: "the hotel booking from March",
// "photos from last summer", "from 2019". Months in English and in the
// person's language (Qt's names for them); the other phrases are ordinary
// texts for translation, several to one, with | between them.
#include <QDate>
#include <QString>

#include <QLocale>

namespace zirah::meaning
{
struct When
{
    QDate from, to;        // from the first day up to (not with) the last
    bool month = false;    // a whole month: shown as "March 2026"; else as it was typed
    bool year = false;          // a year by itself
    QString said;          // the words it was said in
    QString rest;          // the text without them
    bool valid() const { return from.isValid() && to.isValid() && from < to; }
};
When when(const QString &text, const QDate &today, const QLocale &language = QLocale());
}
