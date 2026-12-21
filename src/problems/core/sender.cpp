// SPDX-License-Identifier: GPL-3.0-or-later
#include "sender.h"
#include "store.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>

namespace problems
{
Answer callSender(const QJsonObject &request, int ms)
{
    Answer a;
    if (!available()) { a.error = QStringLiteral("off"); return a; }
    QString program = qEnvironmentVariable("ZIRAH_PROBLEMS_SEND");
    if (program.isEmpty()) program = QStringLiteral("/usr/libexec/zirah-problems-send");
    QProcess p;
    p.start(program, {});
    if (!p.waitForStarted(5000)) { a.error = QStringLiteral("failed"); return a; }
    p.write(QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n');
    p.closeWriteChannel();
    if (!p.waitForFinished(ms)) { p.kill(); p.waitForFinished(1000); a.error = QStringLiteral("offline"); return a; }
    const QJsonObject o = QJsonDocument::fromJson(p.readAllStandardOutput().trimmed()).object();
    a.ok = o.value(QLatin1String("ok")).toBool();
    a.error = a.ok ? QString() : o.value(QLatin1String("error")).toString(QStringLiteral("failed"));
    a.data = o;
    return a;
}

Answer sendOne(QJsonObject &report)
{
    const Answer a = callSender(QJsonObject{{"op", "send"}, {"body", report.value(QLatin1String("body"))}});
    if (a.ok && a.data.value(QLatin1String("number")).toString().startsWith(QLatin1String("R-"))) {
        report["state"] = QStringLiteral("sent");
        report["number"] = a.data.value(QLatin1String("number")).toString();
        report["key"] = a.data.value(QLatin1String("key")).toString();
        report["sentAt"] = QDateTime::currentDateTime().toString(Qt::ISODate);
        report["status"] = QStringLiteral("sent");
        // What went is kept (the person may look at it again); the words of the
        // receiver's answer aren't needed
        save(report);
        countSent();
    } else if (a.error == QLatin1String("refused")) {
        report["state"] = QStringLiteral("refused");
        report["detail"] = a.data.value(QLatin1String("detail")).toString().left(300);
        save(report);
    }
    return a;
}

int sendWaiting(bool *offline)
{
    if (offline) *offline = false;
    int sent = 0;
    const bool itself = choice().mode == QLatin1String("itself");
    for (QJsonObject r : waiting()) {
        // Waiting to go by itself, but the person turned that off meanwhile
        if (!itself && r.value(QLatin1String("sentBy")).toString() == QLatin1String("itself")) {
            remove(r.value(QLatin1String("id")).toString());
            continue;
        }
        const Answer a = sendOne(r);
        if (a.ok) ++sent;
        else if (a.error == QLatin1String("offline") || a.error == QLatin1String("busy") || a.error == QLatin1String("failed")) {
            if (offline) *offline = true;
            break;     // the rest waits too
        }
    }
    return sent;
}

bool checkStatus(bool evenIfDone)
{
    if (!evenIfDone && lastChecked() == QDate::currentDate()) return true;
    QJsonArray numbers;
    QList<QJsonObject> asked;
    for (const QJsonObject &r : all())
        if (r.value(QLatin1String("state")).toString() == QLatin1String("sent") && r.value(QLatin1String("status")).toString() != QLatin1String("gone")
            && numbers.size() < 50) {
            numbers.append(r.value(QLatin1String("number")).toString());
            asked << r;
        }
    if (numbers.isEmpty()) { checked(); return true; }
    const Answer a = callSender(QJsonObject{{"op", "status"}, {"numbers", numbers}});
    if (!a.ok) return false;
    const QJsonObject statuses = a.data.value(QLatin1String("statuses")).toObject();
    for (QJsonObject r : asked) {
        const QJsonObject st = statuses.value(r.value(QLatin1String("number")).toString()).toObject();
        const QString state = st.value(QLatin1String("state")).toString();
        if (state != QLatin1String("sent") && state != QLatin1String("read") && state != QLatin1String("fixed") && state != QLatin1String("gone")) continue;
        r["status"] = state;
        r["fixedIn"] = st.value(QLatin1String("fixedIn")).toString().left(20);
        save(r);
    }
    checked();
    return true;
}

Answer askDelete(const QString &id)
{
    QJsonObject r = load(id);
    Answer a;
    if (r.isEmpty()) { a.error = QStringLiteral("failed"); return a; }
    if (r.value(QLatin1String("state")).toString() != QLatin1String("sent")) {
        // Never went: deleting it here is all there is
        remove(id);
        a.ok = true;
        return a;
    }
    a = callSender(QJsonObject{{"op", "delete"}, {"number", r.value(QLatin1String("number")).toString()}, {"key", r.value(QLatin1String("key")).toString()}});
    // The receiver deleted it, or has no such report any more: either way it's gone
    if (a.ok || a.data.value(QLatin1String("status")).toInt() == 404) {
        remove(id);
        a.ok = true;
    }
    return a;
}
}
