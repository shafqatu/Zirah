// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
/*  What a part of the check-up found, in one shape for every part (the
    Results page, the monthly check-up's note in the weekly report).

    A finding is worth the person's time: something to do or to know, most
    useful first. Everything else is "fine": one short line each, folded away
    under "Fine as they are". No scores, no scary counts (board DoctorMain).

      finding  { id, area, tone, title, text, weight, actions: [action…], short?, vis? }
        id      stable across check-ups ("space.full", "startup.wait.mnt-nas")
        area    speed | startup | space | copies | temps | disk | battery |
                updates | safety | virus | net  (the Results page's icon and colour)
        tone    warn (worth doing) | info (worth knowing) | bad (do it today)
        weight  0–100: the order on the Results page, the most useful first
      action   { id, label, primary }
        id      "go:PAGE"            a page of Doctor's (space, speed, startup…)
                "app:ID ARGS…"       another app (org.zirah.TaskManager)
                "cp:PAGE"            a page of Control Panel's (backup, updates)
                "do:KEY:NAME"        a part's engine does it (app/area.h: its act(NAME));
                                     KEY: speed startup space copies temps health repair safety virus net
        short   the check-up's row when it's the part's only finding ("39.9 GB can go")
        vis     a picture under the text: { kind: "bar", value: 0–1, left, right } ("476 GB used", "36 GB free")
      fine     { area, text }        "Firewall on", "Battery holds 91%"
*/
#include <QLocale>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

namespace doctor
{
inline QVariantMap action(const QString &id, const QString &label, bool primary = false)
{
    return {{QStringLiteral("id"), id}, {QStringLiteral("label"), label}, {QStringLiteral("primary"), primary}};
}

inline QVariantMap finding(const QString &id, const QString &area, const QString &tone, const QString &title, const QString &text,
                           int weight, const QVariantList &actions = {})
{
    return {{QStringLiteral("id"), id}, {QStringLiteral("area"), area}, {QStringLiteral("tone"), tone},
            {QStringLiteral("title"), title}, {QStringLiteral("text"), text}, {QStringLiteral("weight"), weight},
            {QStringLiteral("actions"), actions}};
}

inline QVariantMap fine(const QString &area, const QString &text)
{
    return {{QStringLiteral("area"), area}, {QStringLiteral("text"), text}};
}

/** A size as disks are sold (1 GB = 1000³ bytes), as Disks and Files write it: "23.7 GB". */
inline QString size(qint64 bytes)
{
    return QLocale::system().formattedDataSize(qMax<qint64>(0, bytes), 1, QLocale::DataSizeSIFormat);
}
}
