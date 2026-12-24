#include "spellwatcher.h"
#include "spellclient.h"

#include <QHash>
#include <QImage>
#include <QKeyEvent>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QQuickTextDocument>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSGImageNode>
#include <QSGTransformNode>
#include <QSGTexture>
#include <QTextBoundaryFinder>
#include <QTextCursor>
#include <QTextDocument>

#include <algorithm>
#include <cmath>

namespace
{
// The wave: 4 points long, 3 high (as the canvas board draws it)
constexpr qreal WaveLength = 4;
constexpr qreal WaveHeight = 3;
// Enough for a long letter; a field with more stops marking there
constexpr int MostMarks = 3000;

/** A piece of text that isn't words to check: an address, a path, a file, code */
bool notWords(QStringView chunk)
{
    static const QString signs = QStringLiteral("/\\@_#<>{}[]|=~^`$%&+");
    for (qsizetype i = 0; i < chunk.size(); ++i) {
        const QChar c = chunk.at(i);
        if (signs.contains(c) || c.isDigit()) return true;
        // a dot between letters: example.com, notes.txt, e.g.
        if (c == u'.' && i > 0 && i + 1 < chunk.size() && chunk.at(i - 1).isLetter() && chunk.at(i + 1).isLetter()) return true;
    }
    return false;
}

// One picture of a long wave; each marked word shows as much of it as it is
// wide. Image nodes, not a texture repeated by a material of our own: the
// software renderer (computers and machines without a graphics card) draws
// only Qt's own kinds of node, and would show no line at all. A transform
// node that moves nothing holds them: the software renderer places a piece
// added later by its holder, and knows only such holders (with a plain node
// the lines landed in the window's corner).
constexpr int StripWaves = 128;
class WaveNode : public QSGTransformNode
{
public:
    ~WaveNode() override
    {
        clear();
        delete m_texture;
    }
    void clear()
    {
        while (QSGNode *n = firstChild()) {
            removeChildNode(n);
            delete n;
        }
    }
    QSGTexture *m_texture = nullptr;
    qreal m_scale = 0;
    qreal m_strip = 0;   // the picture's length, in points
};
}   // namespace

SpellWatcher::SpellWatcher(QQuickItem *parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents);
    m_scanSoon.setSingleShot(true);
    m_scanSoon.setInterval(250);
    connect(&m_scanSoon, &QTimer::timeout, this, &SpellWatcher::scan);
    m_placeSoon.setSingleShot(true);
    m_placeSoon.setInterval(16);
    connect(&m_placeSoon, &QTimer::timeout, this, &SpellWatcher::layoutWaves);
    SpellClient *client = SpellClient::instance();
    // Answers came: mark them (from what's known, so it's quick)
    connect(client, &SpellClient::answered, this, [this] {
        if (!m_scanSoon.isActive() || m_scanSoon.remainingTime() > 30) m_scanSoon.start(30);
    });
    connect(client, &SpellClient::changed, this, [this] {
        emit stateChanged();
        m_scanSoon.start(30);
    });
}

void SpellWatcher::itemChange(ItemChange change, const ItemChangeData &value)
{
    if (change == ItemParentHasChanged && m_ownTarget) {
        if (m_target) {
            m_target->removeEventFilter(this);
            disconnect(m_target, nullptr, this, nullptr);
        }
        m_target = value.item;
        hook();
        emit targetChanged();
    } else if (change == ItemDevicePixelRatioHasChanged || change == ItemSceneChange) {
        m_newTexture = true;
        update();
    }
    QQuickItem::itemChange(change, value);
}

void SpellWatcher::setTarget(QQuickItem *t)
{
    m_ownTarget = false;
    if (t == m_target) return;
    if (m_target) {
        m_target->removeEventFilter(this);
        disconnect(m_target, nullptr, this, nullptr);
    }
    m_target = t;
    hook();
    emit targetChanged();
}

void SpellWatcher::hook()
{
    m_bad.clear();
    m_waves.clear();
    m_ignored.clear();
    m_writing = false;
    update();
    if (!m_target) return;
    m_target->installEventFilter(this);
    const QMetaObject *meta = m_target->metaObject();
    auto join = [&](const char *signal, const char *slot) {
        if (meta->indexOfSignal(QMetaObject::normalizedSignature(signal + 1).constData()) >= 0) connect(m_target, signal, this, slot);
    };
    join(SIGNAL(textChanged()), SLOT(onTextChanged()));
    join(SIGNAL(cursorPositionChanged()), SLOT(onCursorMoved()));
    join(SIGNAL(contentSizeChanged()), SLOT(onLayoutChanged()));
    join(SIGNAL(widthChanged()), SLOT(onLayoutChanged()));
    join(SIGNAL(fontChanged(QFont)), SLOT(onLayoutChanged()));
    join(SIGNAL(cursorRectangleChanged()), SLOT(onLayoutChanged()));   // (a line that scrolls sideways)
    join(SIGNAL(activeFocusChanged(bool)), SLOT(onFocusChanged()));
    join(SIGNAL(readOnlyChanged(bool)), SLOT(onStateChanged()));
    join(SIGNAL(echoModeChanged(QQuickTextInput::EchoMode)), SLOT(onStateChanged()));
    join(SIGNAL(enabledChanged()), SLOT(onStateChanged()));
    emit stateChanged();
    m_scanSoon.start(0);
}

void SpellWatcher::setField(const QString &f)
{
    if (f == m_field) return;
    m_field = f;
    emit fieldChanged();
    emit stateChanged();
    m_scanSoon.start(0);
}

void SpellWatcher::setPlace(const QString &p)
{
    if (p == m_place) return;
    m_place = p;
    emit fieldChanged();
}

void SpellWatcher::setApp(const QString &a)
{
    if (a == m_app) return;
    m_app = a;
    emit fieldChanged();
}

void SpellWatcher::setActive(bool a)
{
    if (a == m_active) return;
    m_active = a;
    emit stateChanged();
    m_scanSoon.start(0);
}

void SpellWatcher::setColor(const QColor &c)
{
    if (c == m_color) return;
    m_color = c;
    m_newTexture = true;
    emit colorChanged();
    update();
}

void SpellWatcher::setCardOpen(bool o)
{
    if (o == m_cardOpen) return;
    m_cardOpen = o;
    emit cardOpenChanged();
}

void SpellWatcher::setSkipQuotes(bool q)
{
    if (q == m_skipQuotes) return;
    m_skipQuotes = q;
    emit stateChanged();
    m_scanSoon.start(0);
}

void SpellWatcher::setMenuKeys(bool m)
{
    if (m == m_menuKeys) return;
    m_menuKeys = m;
    emit menuKeysChanged();
}

bool SpellWatcher::writable() const
{
    if (!m_target || !m_target->isEnabled()) return false;
    if (m_target->property("readOnly").toBool()) return false;
    // A password (or a field that hides what's written)
    const QVariant echo = m_target->property("echoMode");
    return !echo.isValid() || echo.toInt() == 0;
}

bool SpellWatcher::on() const { return SpellClient::instance()->on(); }
bool SpellWatcher::switchedOff() const { return SpellClient::instance()->isOff(m_field); }
QVariantList SpellWatcher::languages() const { return SpellClient::instance()->languages(); }

bool SpellWatcher::checking() const
{
    return m_active && writable() && on() && !switchedOff();
}

QString SpellWatcher::text() const
{
    if (!m_target) return {};
    const int length = m_target->property("length").toInt();
    QString s;
    QMetaObject::invokeMethod(m_target, "getText", Qt::DirectConnection, Q_RETURN_ARG(QString, s), Q_ARG(int, 0), Q_ARG(int, length));
    return s;
}

int SpellWatcher::cursor() const
{
    return m_target ? m_target->property("cursorPosition").toInt() : -1;
}

QList<SpellWatcher::Word> SpellWatcher::words(const QString &s) const
{
    QList<Word> list;
    // What's between spaces and isn't words (an address, a path) is left out whole
    QList<QPair<int, int>> skip;
    if (m_skipQuotes) {
        // "> " lines: what the answered message said
        for (int i = 0; i < s.size();) {
            int end = int(s.indexOf(u'\n', i));
            if (end < 0) end = int(s.size());
            if (s.at(i) == u'>' || (i < end && QStringView(s).mid(i, end - i).trimmed().startsWith(u'>'))) skip.append({i, end});
            i = end + 1;
        }
    }
    for (int i = 0; i < s.size();) {
        while (i < s.size() && s.at(i).isSpace()) ++i;
        const int from = i;
        while (i < s.size() && !s.at(i).isSpace()) ++i;
        if (i > from && notWords(QStringView(s).mid(from, i - from))) skip.append({from, i});
    }
    std::sort(skip.begin(), skip.end());
    QTextBoundaryFinder finder(QTextBoundaryFinder::Word, s);
    int start = -1;
    qsizetype skipAt = 0;
    // (toNextBoundary moves past where the finder stands: a word at the very
    // start of the text begins there)
    if (finder.isAtBoundary() && (finder.boundaryReasons() & QTextBoundaryFinder::StartOfItem)) start = 0;
    for (qsizetype at = finder.toNextBoundary(); at >= 0; at = finder.toNextBoundary()) {
        const auto reasons = finder.boundaryReasons();
        if ((reasons & QTextBoundaryFinder::EndOfItem) && start >= 0) {
            const int end = int(at);
            while (skipAt < skip.size() && skip.at(skipAt).second <= start) ++skipAt;
            const bool skipped = skipAt < skip.size() && skip.at(skipAt).first <= start;
            const QString w = s.mid(start, end - start);
            bool letters = false;
            for (const QChar c : w) letters = letters || c.isLetter();
            if (!skipped && letters && w.size() >= 2) list.append({start, end, w});
            start = -1;
        }
        if (reasons & QTextBoundaryFinder::StartOfItem) start = int(at);
    }
    return list;
}

void SpellWatcher::scan()
{
    m_scanSoon.stop();
    QList<Word> bad;
    QList<Unchecked> unchecked;
    if (checking()) {
        SpellClient *client = SpellClient::instance();
        const QString s = text();
        const int here = m_writing && m_target && m_target->hasActiveFocus() ? cursor() : -1;
        for (const Word &w : words(s)) {
            if (here >= w.start && here <= w.end) continue;   // still being written
            if (m_ignored.contains(w.text)) continue;
            const int status = client->status(w.text);
            if (status == 0) {
                bad.append(w);
                if (bad.size() >= MostMarks) break;
            } else if (status == 1 && unchecked.size() < MostMarks) {
                // (letters none of the person's lists is for: a hint, never a mark)
                const QString lang = client->looksLike(w.text);
                if (!lang.isEmpty()) unchecked.append({w, lang});
            }
        }
        // The first ones' suggestions, so a right-click has them at once
        for (int i = 0; i < bad.size() && i < 8; ++i) client->prefetch(bad.at(i).text);
    }
    const QVariantMap before = this->unchecked();
    const qsizetype marked = m_bad.size();
    m_bad = bad;
    m_unchecked = unchecked;
    const bool counted = bad.size() != marked || this->unchecked() != before;
    layoutWaves();
    if (counted) emit marksChanged();
}

void SpellWatcher::layoutWaves()
{
    m_placeSoon.stop();
    m_waves.clear();
    for (const Word &w : std::as_const(m_bad)) {
        const QRectF a = rectOf(w.start, w.start), b = rectOf(w.end, w.end);
        if (a.isNull() || std::abs(a.bottom() - b.bottom()) > a.height() / 2) continue;   // (split over two lines)
        const qreal left = std::min(a.x(), b.x()), right = std::max(a.x(), b.x());
        if (right - left < 2) continue;
        m_waves.append(QRectF(left, a.bottom() - WaveHeight + 0.5, right - left, WaveHeight));
    }
    update();
}

QRectF SpellWatcher::rectOf(int start, int end) const
{
    if (!m_target) return {};
    QRectF a, b;
    QMetaObject::invokeMethod(m_target, "positionToRectangle", Qt::DirectConnection, Q_RETURN_ARG(QRectF, a), Q_ARG(int, start));
    if (end == start) return a;
    QMetaObject::invokeMethod(m_target, "positionToRectangle", Qt::DirectConnection, Q_RETURN_ARG(QRectF, b), Q_ARG(int, end));
    return a.united(b);
}

QVariantList SpellWatcher::rectsOf(int start, int end) const
{
    QVariantList out;
    if (!m_target || end <= start) return out;
    end = std::min(end, start + 4000);
    const auto at = [this](int pos) {
        QRectF r;
        QMetaObject::invokeMethod(m_target, "positionToRectangle", Qt::DirectConnection, Q_RETURN_ARG(QRectF, r), Q_ARG(int, pos));
        return r;
    };
    QRectF line = at(start), last = line;
    qreal step = line.height() / 2;    // a letter's width, roughly
    for (int pos = start + 1; pos <= end; ++pos) {
        const QRectF r = at(pos);
        if (std::abs(r.y() - last.y()) > last.height() / 2) {
            // A new line: this one ends after its last letter
            out.append(QRectF(line.x(), line.y(), std::max<qreal>(step, last.x() + step - line.x()), line.height()));
            line = r;
        } else if (r.x() > last.x()) {
            step = r.x() - last.x();
        }
        last = r;
    }
    out.append(QRectF(line.x(), line.y(), std::max<qreal>(1, last.x() - line.x()), line.height()));
    return out;
}

QSGNode *SpellWatcher::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    auto *node = static_cast<WaveNode *>(old);
    if (m_waves.isEmpty() || !window()) {
        delete node;
        return nullptr;
    }
    if (!node) node = new WaveNode;
    node->clear();
    const qreal scale = window()->effectiveDevicePixelRatio();
    if (m_newTexture || node->m_scale != scale || !node->m_texture) {
        // The wave drawn smooth at the screen's own size, many times over
        const int period = std::max(2, int(std::lround(WaveLength * scale)));
        const int w = period * StripWaves;
        const int h = std::max(2, int(std::ceil(WaveHeight * scale)));
        QImage image(w, h, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter p(&image);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(m_color, std::max(1.0, 1.15 * scale), Qt::SolidLine, Qt::FlatCap));
        QPainterPath path;
        const qreal middle = h / 2.0, high = (h - 1.2 * scale) / 2.0;
        for (int i = -2; i <= w * 4 + 2; ++i) {
            const qreal x = i / 4.0;
            const QPointF pt(x, middle - high * std::sin(2 * M_PI * x / period));
            if (i == -2) path.moveTo(pt);
            else path.lineTo(pt);
        }
        p.drawPath(path);
        p.end();
        delete node->m_texture;
        node->m_texture = window()->createTextureFromImage(image);
        node->m_scale = scale;
        node->m_strip = w / scale;
        m_newTexture = false;
    }
    const QSize size = node->m_texture->textureSize();
    for (const QRectF &r : std::as_const(m_waves)) {
        // (a line longer than the picture takes it again, wave for wave)
        for (qreal x = r.left(); x < r.right() - 0.5; x += node->m_strip) {
            const qreal length = std::min(node->m_strip, r.right() - x);
            QSGImageNode *piece = window()->createImageNode();
            piece->setTexture(node->m_texture);
            piece->setOwnsTexture(false);
            piece->setFiltering(QSGTexture::Linear);
            piece->setRect(QRectF(x, r.top(), length, r.height()));
            piece->setSourceRect(QRectF(0, 0, std::min<qreal>(size.width(), length * scale), size.height()));
            node->appendChildNode(piece);
        }
    }
    return node;
}

void SpellWatcher::onTextChanged()
{
    m_writing = m_target && m_target->hasActiveFocus();
    m_scanSoon.start(250);
}

void SpellWatcher::onCursorMoved()
{
    // Moved without writing (a click, an arrow): the word left behind is checked now
    const int length = m_target ? m_target->property("length").toInt() : -1;
    if (length == m_lengthAtMove && m_writing) {
        m_writing = false;
        m_scanSoon.start(0);
    }
    m_lengthAtMove = length;
}

void SpellWatcher::onLayoutChanged()
{
    if (!m_bad.isEmpty() && !m_placeSoon.isActive()) m_placeSoon.start();
}

void SpellWatcher::onFocusChanged()
{
    if (m_target && !m_target->hasActiveFocus() && m_writing) {
        m_writing = false;
        m_scanSoon.start(0);
    }
}

void SpellWatcher::onStateChanged()
{
    emit stateChanged();
    m_scanSoon.start(0);
}

void SpellWatcher::recheck()
{
    m_scanSoon.start(0);
}

void SpellWatcher::openSettings()
{
    const QString dev = qEnvironmentVariable("ZIRAH_OPEN");
    QProcess::startDetached(dev.isEmpty() ? QStringLiteral("/usr/libexec/zirah-open") : dev, {QStringLiteral("spelling")});
}

QVariantMap SpellWatcher::unchecked() const
{
    if (m_unchecked.isEmpty()) return {};
    // The letters most of them are in (Cyrillic, with a Greek word), how many
    // are in them ("9 words in Cyrillic letters"), and the language most of
    // those look like (Russian, with a Ukrainian word)
    const auto lettersOf = [](const QString &word) {
        for (const QChar c : word)
            if (c.isLetter()) return int(c.script());
        return int(QChar::Script_Unknown);
    };
    QHash<int, int> inLetters;
    QHash<QString, int> asLanguage;
    int letters = -1;
    for (const Unchecked &u : m_unchecked) {
        const int s = lettersOf(u.word.text);
        if (++inLetters[s] > inLetters.value(letters)) letters = s;
        ++asLanguage[u.lang];
    }
    QString most;
    for (const Unchecked &u : m_unchecked)
        if (lettersOf(u.word.text) == letters && asLanguage.value(u.lang) > asLanguage.value(most)) most = u.lang;
    return {{"count", int(m_unchecked.size())}, {"lang", most}, {"of", inLetters.value(letters)}};
}

QVariantMap SpellWatcher::uncheckedAt(int position) const
{
    for (const Unchecked &u : m_unchecked)
        if (position >= u.word.start && position <= u.word.end)
            return {{"start", u.word.start}, {"end", u.word.end}, {"word", u.word.text}, {"lang", u.lang}};
    return {};
}

void SpellWatcher::addLanguage(const QString &lang)
{
    // (zirah-open takes only the languages it knows; anything else: none picked)
    const QString dev = qEnvironmentVariable("ZIRAH_OPEN");
    QStringList args{QStringLiteral("add-spelling")};
    static const QRegularExpression code(QStringLiteral("^[a-z]{2,3}$"));
    if (code.match(lang).hasMatch()) args << lang;
    QProcess::startDetached(dev.isEmpty() ? QStringLiteral("/usr/libexec/zirah-open") : dev, args);
}

QVariantMap SpellWatcher::markAt(int position) const
{
    for (const Word &w : m_bad)
        if (position >= w.start && position <= w.end) return {{"start", w.start}, {"end", w.end}, {"word", w.text}};
    return {};
}

QVariantMap SpellWatcher::next(int from) const
{
    if (m_bad.isEmpty()) return {};
    int i = 0;   // (the word the cursor is in counts)
    while (i < m_bad.size() && m_bad.at(i).end < from) ++i;
    if (i == m_bad.size()) i = 0;   // from the start again
    const Word &w = m_bad.at(i);
    return {{"start", w.start}, {"end", w.end}, {"word", w.text}, {"index", i + 1}, {"total", int(m_bad.size())}};
}

QStringList SpellWatcher::suggestions(const QString &word)
{
    return SpellClient::instance()->suggestions(word);
}

QStringList SpellWatcher::checkedIn(const QString &word)
{
    QStringList in;
    SpellClient::instance()->suggestions(word, &in);
    return in;
}

void SpellWatcher::replace(int start, int end, const QString &with)
{
    if (!m_target || !writable()) return;
    if (auto *doc = qobject_cast<QQuickTextDocument *>(m_target->property("textDocument").value<QObject *>()); doc && doc->textDocument()) {
        // One step for Undo, in the word's own style
        QTextCursor c(doc->textDocument());
        c.setPosition(start);
        c.setPosition(end, QTextCursor::KeepAnchor);
        c.insertText(with);
    } else {
        QMetaObject::invokeMethod(m_target, "remove", Qt::DirectConnection, Q_ARG(int, start), Q_ARG(int, end));
        QMetaObject::invokeMethod(m_target, "insert", Qt::DirectConnection, Q_ARG(int, start), Q_ARG(QString, with));
    }
    m_target->setProperty("cursorPosition", start + int(with.size()));
    m_writing = false;
    scan();
}

int SpellWatcher::replaceAll(const QString &word, const QString &with)
{
    if (!m_target || !writable() || word.isEmpty()) return 0;
    QList<Word> found;
    for (const Word &w : words(text()))
        if (w.text == word) found.append(w);
    if (found.isEmpty()) return 0;
    if (auto *doc = qobject_cast<QQuickTextDocument *>(m_target->property("textDocument").value<QObject *>()); doc && doc->textDocument()) {
        QTextCursor c(doc->textDocument());
        c.beginEditBlock();
        for (qsizetype i = found.size() - 1; i >= 0; --i) {
            c.setPosition(found.at(i).start);
            c.setPosition(found.at(i).end, QTextCursor::KeepAnchor);
            c.insertText(with);
        }
        c.endEditBlock();
    } else {
        for (qsizetype i = found.size() - 1; i >= 0; --i) {
            QMetaObject::invokeMethod(m_target, "remove", Qt::DirectConnection, Q_ARG(int, found.at(i).start), Q_ARG(int, found.at(i).end));
            QMetaObject::invokeMethod(m_target, "insert", Qt::DirectConnection, Q_ARG(int, found.at(i).start), Q_ARG(QString, with));
        }
    }
    m_writing = false;
    scan();
    return int(found.size());
}

void SpellWatcher::addWord(const QString &word)
{
    SpellClient::instance()->add(word, m_app);
    scan();
}

void SpellWatcher::ignore(const QString &word)
{
    m_ignored.insert(word);
    scan();
}

void SpellWatcher::turnOff()
{
    if (!m_field.isEmpty()) SpellClient::instance()->setOff(m_field, m_place, true);
    else m_active = false;   // (a field without a name: just this once)
    emit stateChanged();
    scan();
}

void SpellWatcher::turnOn()
{
    if (!m_field.isEmpty()) SpellClient::instance()->setOff(m_field, m_place, false);
    m_active = true;
    emit stateChanged();
    scan();
}

bool SpellWatcher::eventFilter(QObject *watched, QEvent *event)
{
    if (watched != m_target || (event->type() != QEvent::KeyPress && event->type() != QEvent::ShortcutOverride))
        return QQuickItem::eventFilter(watched, event);
    auto *k = static_cast<QKeyEvent *>(event);
    const Qt::KeyboardModifiers mods = k->modifiers() & ~Qt::KeypadModifier;
    const int key = k->key();
    const bool f7 = key == Qt::Key_F7 && mods == Qt::NoModifier && checking();
    const bool menu = m_menuKeys && ((key == Qt::Key_F10 && mods == Qt::ShiftModifier) || (key == Qt::Key_Menu && mods == Qt::NoModifier));
    const bool forCard = m_cardOpen && mods == Qt::NoModifier
                         && (key == Qt::Key_Escape || key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Up || key == Qt::Key_Down || key == Qt::Key_F7);
    if (!f7 && !menu && !forCard) {
        // Writing something else closes the card
        if (m_cardOpen && event->type() == QEvent::KeyPress && !k->text().isEmpty()) emit cardKey(0);
        return false;
    }
    // Ours: no shortcut of the app's takes it first
    event->accept();
    if (event->type() == QEvent::ShortcutOverride) return true;
    if (forCard) emit cardKey(key);
    else if (f7) emit nextWanted();
    else {
        const QRectF r = rectOf(cursor(), cursor());
        emit menuWanted(r.x(), r.bottom(), true);
    }
    return true;
}
