#pragma once
// What a plugin may put on the top bar or in Quick settings, checked before
// the shell draws any of it (src/widgets/CONTRACT.md, "Shell ↔ host"). The
// shell is a protected program: it never runs a plugin's code, it only draws
// these few values, and anything outside the limits is dropped or replaced.
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace zirah::pluginitems
{
/** The kit's symbols a plugin may use. */
const QStringList &symbols();
/** Zirah's own symbols, never a plugin's (they'd look like Zirah asking): shown as "puzzle". */
const QStringList &zirahOnly();
/** A symbol as the shell will draw it: one of symbols(), else "puzzle". */
QString symbol(const QString &asked);
/** Text as it may be shown: no control or direction-changing characters, whitespace
    made single spaces, at most max characters (an ellipsis when cut). */
QString text(const QString &asked, int max);
/** A plugin's id as the shell keeps it, or "" when it isn't one. */
QString id(const QString &asked);

/** One line from the widget host, checked. kind is "item", "tile" or "gone"; for item and
    tile, value holds only the fields the shell draws. False (with why) when it's dropped. */
struct Line
{
    QString kind;
    QString id;
    QString goneKind;    // for "gone": item or tile
    QVariantMap value;
};
bool read(const QByteArray &line, Line *out, QString *why = nullptr);
}
