#pragma once
// Long lines stay typable (0.9.13). The input method asks a text box for
// the text around the cursor (Qt's ImSurroundingText: the cursor's whole
// line) and Qt 6.8.2's text-input-v3 (qwaylandtextinputv3.cpp, updateState)
// sends it to the compositor, which hands it to Fcitx. One Wayland message
// can't be long: the protocol allows 4000 bytes, the compositor's
// libwayland 1.23 reads at most 4096 bytes a message (neither Wayfire nor
// its wlroots asks for more), and the size field is 16 bits. Qt cuts a long
// line down to 4000 bytes only when nothing is selected. A selection over
// 4000 bytes goes whole, and one that reaches into another line (the anchor
// before or after the cursor's line) is sliced outside the string, sending
// heap bytes along. From ~4070 bytes the compositor stops reading the app
// (its window freezes); over 64 KiB the size wraps and Wayfire ends the app
// with "invalid arguments for zwp_text_input_v3.set_surrounding_text".
// Selecting a 100,000-letter line in Notes did that (31 Dec 2026); any Qt
// text box could. (Seen in Qt's own debug lines, qt.qpa.wayland.textinput,
// in Zirah's Wayfire, and with WAYLAND_DEBUG=server in a test compositor on
// the same libwayland, with Fcitx on.)
//
// So each Zirah program answers that question itself with at most 4000
// bytes: the cursor, as much of the selection as fits next to it (its far
// end moved in), and text before and after it. Qt then has nothing to cut,
// and what Fcitx reads beside the cursor (voice typing's space and its
// corrections) is the box's own text. A line that fits is left alone.
// Every program with windows starts it as it starts (keepSurroundingTextShort).
#include <QCoreApplication>
#include <QEvent>
#include <QGuiApplication>
#include <QInputMethodQueryEvent>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariant>

namespace zirah {
namespace surrounding {

/** The protocol's limit for the text (text-input-unstable-v3.xml, set_surrounding_text) */
constexpr int kMaxBytes = 4000;

struct Piece
{
    QString text;
    int cursor = 0;   // in `text`, in UTF-16 units as Qt counts
    int anchor = 0;
};

/** UTF-8 bytes of the unit at i: a surrogate pair counts 4 at its first unit and 0 at its
 *  second; a lone surrogate counts 3 (Qt writes a replacement for it, never more) */
inline int unitBytes(const QString &s, qsizetype i)
{
    const char16_t c = s.at(i).unicode();
    if (c < 0x80) return 1;
    if (c < 0x800) return 2;
    if (QChar::isHighSurrogate(c) && i + 1 < s.size() && QChar::isLowSurrogate(s.at(i + 1).unicode())) return 4;
    if (QChar::isLowSurrogate(c) && i > 0 && QChar::isHighSurrogate(s.at(i - 1).unicode())) return 0;
    return 3;
}

/** UTF-8 bytes of s[from, to) */
inline qsizetype bytes(const QString &s, qsizetype from, qsizetype to)
{
    qsizetype n = 0;
    for (qsizetype i = from; i < to; ++i) n += unitBytes(s, i);
    return n;
}

/** i, or the start of the pair that i is in the middle of (a text box never puts
 *  the cursor there; if one did, the pieces' edges would split the pair) */
inline qsizetype wholeAt(const QString &s, qsizetype i)
{
    if (i > 0 && i < s.size() && QChar::isLowSurrogate(s.at(i).unicode()) && QChar::isHighSurrogate(s.at(i - 1).unicode()))
        return i - 1;
    return i;
}

/** Moves `start` back over whole characters while `used` stays within `limit`; never past `floor` */
inline void growBack(const QString &s, qsizetype &start, qsizetype floor, qsizetype &used, qsizetype limit)
{
    while (start > floor) {
        qsizetype step = 1;
        // a pair goes in whole or not at all
        if (start - 2 >= floor && QChar::isLowSurrogate(s.at(start - 1).unicode()) && QChar::isHighSurrogate(s.at(start - 2).unicode()))
            step = 2;
        const qsizetype cost = bytes(s, start - step, start);
        if (used + cost > limit) break;
        used += cost;
        start -= step;
    }
}

/** Moves `end` on over whole characters while `used` stays within `limit`; never past `ceiling` */
inline void growOn(const QString &s, qsizetype &end, qsizetype ceiling, qsizetype &used, qsizetype limit)
{
    while (end < ceiling) {
        qsizetype step = 1;
        if (end + 2 <= ceiling && QChar::isHighSurrogate(s.at(end).unicode()) && QChar::isLowSurrogate(s.at(end + 1).unicode()))
            step = 2;
        const qsizetype cost = bytes(s, end, end + step);
        if (used + cost > limit) break;
        used += cost;
        end += step;
    }
}

/**
 * The part of `text` (the cursor's line) to tell the input method about,
 * at most `maxBytes` of UTF-8. False when the whole line fits: then it's
 * left as it is. Cursor and anchor outside the line are taken as its ends.
 * Its edges never split a pair of UTF-16 units (one letter outside the BMP).
 */
inline bool cut(const QString &text, int cursor, int anchor, Piece *out, int maxBytes = kMaxBytes)
{
    const qsizetype n = text.size();
    // 3 bytes a unit at most (a pair is 4 for two)
    if (n * 3 <= maxBytes || bytes(text, 0, n) <= maxBytes) return false;
    const qsizetype c = wholeAt(text, qBound(qsizetype(0), qsizetype(cursor), n));
    const qsizetype a = wholeAt(text, qBound(qsizetype(0), qsizetype(anchor), n));
    const qsizetype lo = qMin(c, a), hi = qMax(c, a);
    qsizetype start = c, end = c, used = 0;
    if (bytes(text, lo, hi) > maxBytes) {
        // More selected than fits: some of the line on the cursor's outer side
        // (what's typed next goes beside it), then the selection from the
        // cursor in as far as it goes; its far end is moved in to there
        const qsizetype outer = maxBytes / 8;
        if (c == hi) {
            growOn(text, end, n, used, outer);
            growBack(text, start, lo, used, maxBytes);
        } else {
            growBack(text, start, 0, used, outer);
            growOn(text, end, hi, used, maxBytes);
        }
        out->text = text.mid(start, end - start);
        out->cursor = int(c - start);
        out->anchor = int(c == hi ? 0 : end - start);
        // (a selection always stays one: its first character fits)
        return true;
    }
    // The whole selection, then the rest shared before and after it; what
    // one side can't use (the line ends) goes to the other
    start = lo;
    end = hi;
    used = bytes(text, lo, hi);
    const qsizetype half = used + (maxBytes - used) / 2;
    growBack(text, start, 0, used, half);
    growOn(text, end, n, used, maxBytes);
    growBack(text, start, 0, used, maxBytes);
    out->text = text.mid(start, end - start);
    out->cursor = int(c - start);
    out->anchor = int(a - start);
    return true;
}

/**
 * Watches the whole program: lets the text box answer the input method's
 * question first (the same event, sent on from here), then puts the cut
 * line and the positions in it into the answer. Only on Wayland unless
 * told otherwise (the Mac's own typing counts its positions in the whole
 * text); that is seen at the first question, when the platform is known.
 */
class Cap : public QObject
{
  public:
    explicit Cap(bool anyPlatform, QObject *parent) : QObject(parent), m_on(anyPlatform ? 1 : -1) {}

  protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (event->type() != QEvent::InputMethodQuery) return false;
        auto *query = static_cast<QInputMethodQueryEvent *>(event);
        if (!(query->queries() & Qt::ImSurroundingText)) return false;
        if (m_on < 0) {
            auto *gui = qobject_cast<QGuiApplication *>(QCoreApplication::instance());
            m_on = gui && gui->platformName().startsWith(QLatin1String("wayland")) ? 1 : 0;
        }
        if (!m_on) return false;
        if (m_answering.contains(event)) return false;   // our own pass: on to the text box
        const QPointer<QObject> box(object);
        m_answering.append(event);
        QCoreApplication::sendEvent(object, event);
        m_answering.removeOne(event);
        if (box) shorten(object, query);
        return true;
    }

  private:
    static void shorten(QObject *object, QInputMethodQueryEvent *query)
    {
        const QVariant around = query->value(Qt::ImSurroundingText);
        if (around.typeId() != QMetaType::QString) return;
        const QString text = around.toString();
        if (text.size() * 3 <= kMaxBytes) return;
        // Both positions, asked for here when the question left them out
        const Qt::InputMethodQueries asked = query->queries();
        QVariant cursor = asked & Qt::ImCursorPosition ? query->value(Qt::ImCursorPosition) : QVariant();
        QVariant anchor = asked & Qt::ImAnchorPosition ? query->value(Qt::ImAnchorPosition) : QVariant();
        if (!(asked & Qt::ImCursorPosition) || !(asked & Qt::ImAnchorPosition)) {
            QInputMethodQueryEvent more(Qt::ImCursorPosition | Qt::ImAnchorPosition);
            QCoreApplication::sendEvent(object, &more);
            if (!(asked & Qt::ImCursorPosition)) cursor = more.value(Qt::ImCursorPosition);
            if (!(asked & Qt::ImAnchorPosition)) anchor = more.value(Qt::ImAnchorPosition);
        }
        const int c = cursor.isValid() ? cursor.toInt() : int(text.size());
        const int a = anchor.isValid() ? anchor.toInt() : c;
        Piece piece;
        if (!cut(text, c, a, &piece)) return;
        query->setValue(Qt::ImSurroundingText, piece.text);
        // Qt reads both positions with the text, asked for or not
        query->setValue(Qt::ImCursorPosition, piece.cursor);
        query->setValue(Qt::ImAnchorPosition, piece.anchor);
    }

    int m_on;   // 1 on, 0 off, -1 not known yet
    QList<QEvent *> m_answering;
};

/** Starts the watch, once. It may run while the application object is
 *  still being made (Q_COREAPP_STARTUP_FUNCTION), so it sends that object
 *  nothing: the watch is no child of it and lives as long as the program.
 *  `anyPlatform`: for tests, on every platform. */
inline void install(bool anyPlatform = false)
{
    static Cap *cap = nullptr;
    QCoreApplication *app = QCoreApplication::instance();
    if (cap || !app) return;
    cap = new Cap(anyPlatform, nullptr);
    app->installEventFilter(cap);
}

}   // namespace surrounding

/** Once the application object exists: Q_COREAPP_STARTUP_FUNCTION in
 *  zirahapp.cpp for the apps and in caretrest.cpp for the shell, the lock
 *  screen and the sign-in screen; walled widgets and Office's style (in
 *  LibreOffice) call it themselves. */
inline void keepSurroundingTextShort()
{
    surrounding::install();
}

}   // namespace zirah
