// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
/*  The repair shop's check-up, as it's kept for the owner (Lend it safely,
    the Repair shop preset): ~/.local/state/zirah/doctor/repair-checkup.json in
    the borrower's home. zirah-lendd copies it into the note at take-back, so
    the owner's repair note can show "The shop’s check-up".

    {"version": 1, "lending": ID, "shop": NAME, "updated": t,
     "tests": {TEST: {"tone", "value", "text", "at", …the test's own numbers,
                      "before": {the first result, when a later one differs}}},
     "addons": [{"name", "title", "at"}],
     "firmware": [{"device", "id", "from", "to", "at", "ok", "error"}]}

    TEST: battery keyboard memory disk screen sound. "value" and "text" are in
    the shop's language, as its Hardware page said them; the numbers let the
    owner's side say them again in theirs. Small (zirah-lendd takes it only
    under 256 KB): words at most 400 letters, the newest 50 of each list.
*/
#include <QJsonObject>
#include <QString>

namespace doctor::repair
{
/** ~/.local/state/zirah/doctor/repair-checkup.json */
QString checkupPath();
QJsonObject read(const QString &path = checkupPath());
bool write(const QJsonObject &all, const QString &path = checkupPath());

/** `result` as the latest of `test`; the first result stays as its "before" once a later one differs. */
QJsonObject withTest(QJsonObject all, const QString &test, QJsonObject result);
/** One more add-on or firmware update at the end of its list ("addons", "firmware"). */
QJsonObject withEvent(QJsonObject all, const QString &list, const QJsonObject &event);
}
