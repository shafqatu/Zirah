#pragma once
// The professor's conversation now (16 Dec 2026, "one conversation"): his card
// in the top bar (src/shell/ProfessorPanel.qml) and the Ask Professor window
// (src/ask) carry on the same one. Whichever asks writes it here; the other
// reads it when it opens. In $XDG_RUNTIME_DIR, so it's the person's alone and
// gone when they sign out; the window keeps past conversations in its own
// sealed history (aihistory.h), as the person chose.
//
//   { id, at (ms), from: "card" | "window",
//     turns: [{ q, a, help, src, model, at,
//               did: [{ a: the action, said, sub, ok, why, undo, undone }],
//               buttons: [{ s: suggestion, d: describe() }] }] }

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QVariantMap>

namespace professorchat {

inline QString path()
{
    const QString run = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    return run.isEmpty() ? QString() : run + QStringLiteral("/zirah/professor.json");
}

inline QVariantMap load()
{
    QFile f(path());
    if (path().isEmpty() || !f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.read(2 * 1024 * 1024)).object().toVariantMap();
}

// The last twelve turns are kept; an empty map clears it
inline bool save(QVariantMap c)
{
    if (path().isEmpty()) return false;
    QDir().mkpath(QFileInfo(path()).path());
    QVariantList turns = c.value(QStringLiteral("turns")).toList();
    if (turns.size() > 12) turns = turns.mid(turns.size() - 12);
    c.insert(QStringLiteral("turns"), turns);
    QSaveFile f(path());
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.write(QJsonDocument(QJsonObject::fromVariantMap(c)).toJson(QJsonDocument::Compact));
    return f.commit();
}

}   // namespace professorchat
