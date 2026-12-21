#include "terminalview.h"

#include <QClipboard>
#include <QCursor>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QElapsedTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QPainter>
#include <QProcessEnvironment>
#include <QQuickPaintedItem>
#include <QQuickWindow>
#include <QSGRectangleNode>
#include <QStyleHints>
#include <QTextLayout>
#include <QSysInfo>
#include <QUrl>
#include <QtMath>

#include <fribidi.h>

#include <cerrno>
#include <cmath>
#include <fcntl.h>
#include <pty.h>
#include <pwd.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

namespace
{

VTermScreenCell blankCell()
{
    VTermScreenCell c{};
    c.width = 1;
    c.fg.type = VTERM_COLOR_DEFAULT_FG;
    c.bg.type = VTERM_COLOR_DEFAULT_BG;
    return c;
}

bool isBlank(const VTermScreenCell &c)
{
    return (c.chars[0] == 0 || c.chars[0] == ' ') && VTERM_COLOR_IS_DEFAULT_BG(&c.bg) && !c.attrs.reverse;
}

// The right half of a wide character
bool isContinuation(const VTermScreenCell &c) { return c.chars[0] == uint32_t(-1); }

// Letters written right to left: Hebrew, Arabic and the languages in its
// script (Urdu, Pashto, Persian, Sindhi), Syriac, Thaana, N'Ko, and their
// presentation forms. A line with none is drawn as it always was.
bool rightToLeftLetter(uint32_t c)
{
    return (c >= 0x0590 && c <= 0x08FF) || (c >= 0xFB1D && c <= 0xFDFF) || (c >= 0xFE70 && c <= 0xFEFF)
        || (c >= 0x10800 && c <= 0x10FFF) || (c >= 0x1E800 && c <= 0x1EFFF);
}

QString cellText(const VTermScreenCell &c)
{
    QString s;
    for (int i = 0; i < VTERM_MAX_CHARS_PER_CELL && c.chars[i]; ++i) {
        const char32_t ch = c.chars[i];
        s += QString::fromUcs4(&ch, 1);
    }
    return s;
}

VTermColor toVTerm(const QColor &c)
{
    VTermColor v;
    vterm_color_rgb(&v, uint8_t(c.red()), uint8_t(c.green()), uint8_t(c.blue()));
    return v;
}
}

namespace
{
// One row of a terminal, painted on its own (see terminalview.h). It takes no
// input: clicks, the wheel and the pointer's shape are the view's. Rows sit on
// whole device pixels and their pixmaps are drawn one to one (layoutRows), so
// neighbouring rows meet without a blended line between them.
class TerminalRow : public QQuickPaintedItem
{
  public:
    TerminalRow(TerminalView *view, int row) : QQuickPaintedItem(view), m_view(view), m_row(row)
    {
        setOpaquePainting(false);
        setFillColor(Qt::transparent);
        setAcceptedMouseButtons(Qt::NoButton);
        setSmooth(false);
    }
    void place(qreal shift, qreal band) { m_shift = shift; m_band = band; }
    void paint(QPainter *p) override
    {
        p->translate(-x(), 0);   // the view's columns: the row starts at or left of the view's edge
        m_view->paintRow(p, m_row, m_shift, m_band);
    }

  private:
    TerminalView *m_view;
    int m_row;
    qreal m_shift = 0, m_band = 0;
};

// The smallest whole number of logical pixels, at least `from`, that is also a
// whole number of device pixels (Qt sizes a painted item's pixmap from it)
qreal wholeOnBoth(qreal from, qreal dpr)
{
    const int start = qCeil(from);
    for (int n = start; n < start + 16; ++n)
        if (std::abs(n * dpr - std::round(n * dpr)) < 1e-3) return n;
    return start;
}
}

TerminalView::TerminalView(QQuickItem *parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents, true);   // the background, when it is filled
    setFlag(ItemAcceptsInputMethod, true);
    setAcceptedMouseButtons(Qt::AllButtons);
    setCursor(QCursor(Qt::IBeamCursor));
    setActiveFocusOnTab(true);

    // xterm's colours until the theme sets its own
    static const char *xterm[16] = {"#000000", "#cd0000", "#00cd00", "#cdcd00", "#0000ee", "#cd00cd", "#00cdcd", "#e5e5e5",
                                    "#7f7f7f", "#ff0000", "#00ff00", "#ffff00", "#5c5cff", "#ff00ff", "#00ffff", "#ffffff"};
    for (const char *c : xterm) m_palette << QColor(c);

    m_vt = vterm_new(m_rows, m_cols);
    vterm_set_utf8(m_vt, 1);
    vterm_output_set_callback(m_vt, &TerminalView::onOutput, this);
    m_screen = vterm_obtain_screen(m_vt);
    static VTermScreenCallbacks callbacks = [] {
        VTermScreenCallbacks cb{};
        cb.damage = &TerminalView::onDamage;
        cb.movecursor = &TerminalView::onMoveCursor;
        cb.settermprop = &TerminalView::onSetTermProp;
        cb.bell = &TerminalView::onBell;
        cb.sb_pushline = &TerminalView::onPushLine;
        cb.sb_popline = &TerminalView::onPopLine;
        cb.sb_clear = &TerminalView::onClearScrollback;
        return cb;
    }();
    vterm_screen_set_callbacks(m_screen, &callbacks, this);
    static VTermStateFallbacks fallbacks = [] {
        VTermStateFallbacks fb{};
        fb.osc = &TerminalView::onOsc;
        return fb;
    }();
    vterm_screen_set_unrecognised_fallbacks(m_screen, &fallbacks, this);
    vterm_screen_set_damage_merge(m_screen, VTERM_DAMAGE_SCROLL);
    vterm_screen_enable_altscreen(m_screen, 1);
    vterm_screen_enable_reflow(m_screen, true);
    vterm_state_set_bold_highbright(vterm_obtain_state(m_vt), 1);
    // No clipboard access for programs (OSC 52): a remote program could
    // otherwise read or replace what you copied. Selection callbacks stay unset.
    vterm_screen_reset(m_screen, 1);

    m_repaint.setSingleShot(true);
    m_repaint.setInterval(8);
    connect(&m_repaint, &QTimer::timeout, this, &TerminalView::flushRepaint);
    m_resize.setSingleShot(true);
    m_resize.setInterval(40);
    connect(&m_resize, &QTimer::timeout, this, &TerminalView::resizeTerminal);
    const int flash = QGuiApplication::styleHints()->cursorFlashTime();
    m_blink.setInterval(flash > 0 ? flash / 2 : 530);
    connect(&m_blink, &QTimer::timeout, this, [this] {
        m_blinkOn = !m_blinkOn;
        // As in GNOME's and Firefox's text fields: after 10 s without typing or
        // output the cursor stops blinking and stays lit. Each blink repaints
        // the cursor's row, which without a GPU the compositor then redraws on
        // one core.
        if (++m_blinkTicks * m_blink.interval() >= 10000 && m_blinkOn) m_blink.stop();
        repaintCursor();
        flushRepaint();
    });

    updateMetrics();
    applyColors();
}

TerminalView::~TerminalView()
{
    terminate();
    if (m_vt) vterm_free(m_vt);
}

// ---- look -----------------------------------------------------------------------

void TerminalView::setFontFamily(const QString &f) { if (m_fontFamily == f) return; m_fontFamily = f; updateMetrics(); emit lookChanged(); }
void TerminalView::setFontSize(int px) { px = qBound(6, px, 72); if (m_fontSize == px) return; m_fontSize = px; updateMetrics(); emit lookChanged(); }
void TerminalView::setLineHeight(qreal h) { h = qBound(1.0, h, 2.0); if (qFuzzyCompare(m_lineHeight, h)) return; m_lineHeight = h; updateMetrics(); emit lookChanged(); }
void TerminalView::setForeground(const QColor &c) { if (m_fg == c) return; m_fg = c; applyColors(); emit lookChanged(); }
void TerminalView::setBackground(const QColor &c) { if (m_bg == c) return; m_bg = c; applyColors(); emit lookChanged(); }
void TerminalView::setCursorColor(const QColor &c) { if (m_cursorColor == c) return; m_cursorColor = c; repaintCursor(); emit lookChanged(); }
void TerminalView::setCursorText(const QColor &c) { if (m_cursorText == c) return; m_cursorText = c; repaintCursor(); emit lookChanged(); }
void TerminalView::setSelectionColor(const QColor &c) { if (m_selColor == c) return; m_selColor = c; repaintAll(); emit lookChanged(); }
void TerminalView::setSelectionText(const QColor &c) { if (m_selText == c) return; m_selText = c; repaintAll(); emit lookChanged(); }
void TerminalView::setCursorShape(const QString &s) { if (m_cursorShape == s) return; m_cursorShape = s; repaintCursor(); emit lookChanged(); }
void TerminalView::setPadding(int p) { if (m_padding == p) return; m_padding = qMax(0, p); resizeTerminal(); layoutRows(); repaintAll(); emit lookChanged(); }
void TerminalView::setFillBackground(bool on) { if (m_fillBackground == on) return; m_fillBackground = on; update(); emit lookChanged(); }
void TerminalView::setMonochrome(bool on) { if (m_monochrome == on) return; m_monochrome = on; repaintAll(); emit lookChanged(); }
void TerminalView::setCursorBlink(bool on) { if (m_userBlink == on) return; m_userBlink = on; resetBlink(); emit lookChanged(); }
void TerminalView::setScrollbackLimit(int lines)
{
    lines = qBound(100, lines, 1000000);
    if (m_maxScrollback == lines) return;
    m_maxScrollback = lines;
    while (m_scrollback.size() > m_maxScrollback) { m_scrollback.removeFirst(); ++m_dropped; }
    m_scrollOffset = qMin(m_scrollOffset, int(m_scrollback.size()));
    emit scrollChanged();
    repaintAll();
    emit lookChanged();
}

QVariantList TerminalView::palette() const
{
    QVariantList l;
    for (const QColor &c : m_palette) l << c;
    return l;
}

void TerminalView::setPalette(const QVariantList &colors)
{
    QList<QColor> p;
    for (const QVariant &v : colors) p << v.value<QColor>();
    if (p.size() < 16 || p == m_palette) return;
    m_palette = p.mid(0, 16);
    applyColors();
    emit lookChanged();
}

void TerminalView::applyColors()
{
    const VTermColor fg = toVTerm(m_fg), bg = toVTerm(m_bg);
    vterm_screen_set_default_colors(m_screen, &fg, &bg);
    VTermState *state = vterm_obtain_state(m_vt);
    for (int i = 0; i < 16 && i < m_palette.size(); ++i) {
        const VTermColor c = toVTerm(m_palette.at(i));
        vterm_state_set_palette_color(state, i, &c);
    }
    update();   // the background, if filled
    repaintAll();
}

void TerminalView::updateMetrics()
{
    m_font = QFont(m_fontFamily);
    m_font.setPixelSize(m_fontSize);
    m_font.setStyleHint(QFont::Monospace, QFont::PreferAntialias);
    m_font.setFixedPitch(true);
    m_font.setKerning(false);
    m_font.setHintingPreference(QFont::PreferFullHinting);
    m_fontBold = m_font;
    m_fontBold.setBold(true);
    m_fontItalic = m_font;
    m_fontItalic.setItalic(true);
    m_fontBoldItalic = m_fontBold;
    m_fontBoldItalic.setItalic(true);
    // Urdu, Pashto and Arabic: Naskh, as terminals there use (Nastaliq's tall,
    // slanting words don't fit a row), a word at a time with its letters
    // joined, fitted to the word's cells (paintBidiText)
    m_rtlFont = QFont(QStringList{QStringLiteral("Noto Naskh Arabic"), m_fontFamily});
    m_rtlFont.setPixelSize(qRound(m_fontSize * 1.15));   // Naskh's letters are small beside Latin ones
    m_rtlFontBold = m_rtlFont;
    m_rtlFontBold.setBold(true);

    const QFontMetricsF fm(m_font);
    m_cellW = fm.horizontalAdvance(QLatin1Char('M'));
    if (m_cellW <= 0) m_cellW = m_fontSize * 0.6;
    m_cellH = std::ceil(fm.height() * m_lineHeight);
    m_ascent = std::round(fm.ascent() + (m_cellH - fm.height()) / 2);
    resizeTerminal();
    layoutRows();
    repaintAll();
}

void TerminalView::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    scheduleResize();
    layoutRows();
    if (m_fillBackground) update();
}

// While a window is maximised or a split laid out, a pane can pass through
// sizes it does not keep (a split's second pane briefly a few columns wide).
// Each new width rewraps the text, and lines libvterm brings back from the
// history come back at the narrower width, so a passing size used to leave
// lines cut short (11 Dec 2026). Sizes are therefore taken at most every
// 40 ms, the last one each time; the shell also hears of fewer of them.
// Before the shell runs there is nothing to rewrap, so the size is taken at once.
void TerminalView::scheduleResize()
{
    if (m_master < 0) { resizeTerminal(); return; }
    if (!m_resize.isActive()) m_resize.start();
}

// libvterm 0.3.3 rewraps a line upwards from the row its last part is on; when
// the top row goes on a line whose start is already in the history it walks to
// row -1 and copies a row from before its buffer: after a resize a row of junk
// characters stood where that line's start should be (11 Dec 2026). The top
// row is made a line of its own first; the part in the history could not be
// joined back to it anyway.
void TerminalView::unwrapTopRow()
{
    const VTermLineInfo *info = vterm_state_get_lineinfo(vterm_obtain_state(m_vt), 0);
    if (info) const_cast<VTermLineInfo *>(info)->continuation = 0;
}

QSGNode *TerminalView::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    if (!m_fillBackground || m_bg.alpha() == 0 || !window()) { delete old; return nullptr; }
    auto *node = static_cast<QSGRectangleNode *>(old);
    if (!node) node = window()->createRectangleNode();
    node->setRect(boundingRect());
    node->setColor(m_bg);
    return node;
}

// Each row an item of its own, across the whole width (the padding included).
// An item at a fraction of a device pixel (at 2.5x the view itself may start
// half a pixel in) is drawn with half-covered edges, which left a light line
// between coloured rows: each row starts on a whole device pixel at or above
// its true top, its backgrounds reach to where the next one starts, and its
// text stays at the true position.
void TerminalView::layoutRows()
{
    while (m_rowItems.size() > m_rows) delete m_rowItems.takeLast();
    while (m_rowItems.size() < m_rows) m_rowItems << new TerminalRow(this, int(m_rowItems.size()));
    const qreal dpr = window() ? window()->effectiveDevicePixelRatio() : 1.0;
    const QPointF origin = mapToScene(QPointF(0, 0));
    m_rowsOrigin = origin;
    m_rowsDpr = dpr;
    auto onPixel = [dpr](qreal scene) { return std::floor(scene * dpr + 1e-6) / dpr; };   // scene, snapped down
    const qreal x = onPixel(origin.x()) - origin.x();
    const qreal w = wholeOnBoth(width() - x, dpr);
    const qreal h = wholeOnBoth(m_cellH + 1, dpr);
    for (int r = 0; r < m_rowItems.size(); ++r) {
        const qreal top = origin.y() + m_padding + r * m_cellH;
        const qreal y = onPixel(top);
        const qreal next = onPixel(top + m_cellH);
        auto *row = static_cast<TerminalRow *>(m_rowItems.at(r));
        row->setPosition(QPointF(x, y - origin.y()));
        row->setSize(QSizeF(w, h));
        row->place(top - y, next - y);
    }
    m_dirtyRows.resize(m_rows);
    repaintAll();
}

void TerminalView::itemChange(ItemChange change, const ItemChangeData &data)
{
    QQuickItem::itemChange(change, data);
    if (change == ItemSceneChange || change == ItemDevicePixelRatioHasChanged) layoutRows();
}

void TerminalView::resizeTerminal()
{
    if (width() <= 0 || height() <= 0) return;
    const int cols = qMax(2, int((width() - 2 * m_padding) / m_cellW));
    const int rows = qMax(1, int((height() - 2 * m_padding) / m_cellH));
    if (cols == m_cols && rows == m_rows) return;
    m_resize.stop();
    m_cols = cols;
    m_rows = rows;
    unwrapTopRow();
    vterm_set_size(m_vt, rows, cols);
    vterm_screen_flush_damage(m_screen);
    if (m_master >= 0) {
        winsize ws{};
        ws.ws_row = ushort(rows);
        ws.ws_col = ushort(cols);
        ws.ws_xpixel = ushort(width());
        ws.ws_ypixel = ushort(height());
        ioctl(m_master, TIOCSWINSZ, &ws);
    }
    setScrollOffset(m_scrollOffset);
    emit sizeChanged();
    layoutRows();
}

void TerminalView::scheduleUpdate()
{
    if (!m_repaint.isActive()) m_repaint.start();
}

void TerminalView::flushRepaint()
{
    m_repaint.stop();
    // Moved within the window (a pane, a tab bar) without changing size: place the rows again
    if (window() && (mapToScene(QPointF(0, 0)) != m_rowsOrigin || window()->effectiveDevicePixelRatio() != m_rowsDpr))
        layoutRows();
    for (int r = 0; r < m_rowItems.size(); ++r) {
        if (m_allDirty || m_dirtyRows.value(r)) m_rowItems.at(r)->update();
    }
    m_allDirty = false;
    m_dirtyRows.fill(false);
    if (m_scrollDirty) { m_scrollDirty = false; emit scrollChanged(); }
}

void TerminalView::repaintAll()
{
    m_allDirty = true;
    scheduleUpdate();
}

void TerminalView::repaintLine(qint64 line)
{
    const qint64 r = line - topVisibleLine();
    if (r < 0 || r >= m_dirtyRows.size()) return;
    m_dirtyRows[r] = true;
    scheduleUpdate();
}

void TerminalView::repaintLines(qint64 from, qint64 to)
{
    if (to < from) std::swap(from, to);
    const qint64 top = topVisibleLine();
    from = qMax(from, top);
    to = qMin(to, top + m_dirtyRows.size() - 1);
    for (qint64 line = from; line <= to; ++line) m_dirtyRows[line - top] = true;
    if (from <= to) scheduleUpdate();
}

void TerminalView::repaintCursor() { repaintLine(firstScreenLine() + m_cursor.row); }

TerminalView::Shown TerminalView::shownSelection() const
{
    Pos a = m_selStart, b = m_selEnd;
    if (b < a) std::swap(a, b);
    return {hasSelection(), a, b};
}

// A cell is selected when it lies from a up to b: the rows to repaint are those
// where either end moved, or all of both selections when one of them is gone
void TerminalView::repaintSelection(const Shown &before)
{
    const Shown now = shownSelection();
    if (before.active && now.active) {
        repaintLines(qMin(before.a.line, now.a.line), qMax(before.a.line, now.a.line));
        repaintLines(qMin(before.b.line, now.b.line), qMax(before.b.line, now.b.line));
    } else {
        if (before.active) repaintLines(before.a.line, before.b.line);
        if (now.active) repaintLines(now.a.line, now.b.line);
    }
}

void TerminalView::resetBlink()
{
    m_blinkOn = true;
    m_blinkTicks = 0;
    if (hasActiveFocus() && m_cursorBlinkWanted && m_userBlink) m_blink.start();
    else m_blink.stop();
    repaintCursor();
}

// ---- the program ----------------------------------------------------------------

bool TerminalView::start(const QString &directory, const QStringList &command)
{
    if (m_child > 0) return false;
    const QString dir = !directory.isEmpty() && QFileInfo(directory).isDir() ? directory : QDir::homePath();

    QStringList argv = command;
    if (argv.isEmpty()) {
        QString shell;
        if (const passwd *pw = getpwuid(getuid()); pw && pw->pw_shell && *pw->pw_shell) shell = QString::fromLocal8Bit(pw->pw_shell);
        if (shell.isEmpty() || !QFileInfo(shell).isExecutable()) shell = QStringLiteral("/bin/sh");
        argv << shell;
    }

    // Everything the child needs is prepared before fork(): after it, only
    // the system calls below run in the child.
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("TERM", "xterm-256color");
    env.insert("COLORTERM", "truecolor");
    env.insert("TERM_PROGRAM", "zirah-terminal");
    env.remove("LINES");
    env.remove("COLUMNS");
    QList<QByteArray> argBytes, envBytes;
    for (const QString &a : argv) argBytes << a.toLocal8Bit();
    for (const QString &e : env.toStringList()) envBytes << e.toLocal8Bit();
    std::vector<char *> argp, envp;
    for (QByteArray &b : argBytes) argp.push_back(b.data());
    argp.push_back(nullptr);
    for (QByteArray &b : envBytes) envp.push_back(b.data());
    envp.push_back(nullptr);
    const QByteArray dirBytes = dir.toLocal8Bit();

    winsize ws{};
    ws.ws_row = ushort(m_rows);
    ws.ws_col = ushort(m_cols);
    ws.ws_xpixel = ushort(width());
    ws.ws_ypixel = ushort(height());
    int master = -1;
    const pid_t pid = forkpty(&master, nullptr, nullptr, &ws);
    if (pid < 0) return false;
    if (pid == 0) {
        // The child: default signal handling, no inherited files but the
        // terminal, then the program.
        sigset_t none;
        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, nullptr);
        for (int sig : {SIGINT, SIGQUIT, SIGTERM, SIGHUP, SIGPIPE, SIGCHLD, SIGTSTP, SIGTTIN, SIGTTOU, SIGWINCH})
            signal(sig, SIG_DFL);
        close_range(3, ~0U, 0);
        if (chdir(dirBytes.constData()) != 0 && chdir("/") != 0) _exit(126);
        if (strchr(argp[0], '/')) execve(argp[0], argp.data(), envp.data());
        else execvpe(argp[0], argp.data(), envp.data());
        _exit(127);
    }
    fcntl(master, F_SETFD, FD_CLOEXEC);
    fcntl(master, F_SETFL, fcntl(master, F_GETFL) | O_NONBLOCK);
    m_master = master;
    m_child = pid;
    m_readNotifier = new QSocketNotifier(master, QSocketNotifier::Read, this);
    connect(m_readNotifier, &QSocketNotifier::activated, this, &TerminalView::readPty);
    m_cwd = dir;
    emit workingDirectoryChanged();
    emit runningChanged();
    return true;
}

void TerminalView::readPty()
{
    char buf[65536];
    // A few reads per wake-up, so a flood of output can't freeze the window
    for (int i = 0; i < 16; ++i) {
        const ssize_t n = ::read(m_master, buf, sizeof buf);
        if (n > 0) { vterm_input_write(m_vt, buf, size_t(n)); continue; }
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) break;
        vterm_screen_flush_damage(m_screen);
        childGone();   // end of file or EIO: the program closed its terminal
        return;
    }
    vterm_screen_flush_damage(m_screen);
    scheduleUpdate();
}

void TerminalView::writePty(const QByteArray &bytes)
{
    if (m_master < 0 || bytes.isEmpty()) return;
    if (!m_pending.isEmpty()) {
        // A program that stops reading while output keeps asking the terminal
        // questions (each answer is written here) can't make this grow forever
        if (m_pending.size() + bytes.size() <= (64 << 20)) m_pending += bytes;
        return;
    }
    const ssize_t n = ::write(m_master, bytes.constData(), size_t(bytes.size()));
    const qsizetype done = n < 0 ? 0 : n;
    if (n < 0 && errno != EAGAIN && errno != EINTR) return;
    if (done < bytes.size()) {
        m_pending = bytes.mid(done);
        if (!m_writeNotifier) {
            m_writeNotifier = new QSocketNotifier(m_master, QSocketNotifier::Write, this);
            connect(m_writeNotifier, &QSocketNotifier::activated, this, &TerminalView::flushWrites);
        }
        m_writeNotifier->setEnabled(true);
    }
}

void TerminalView::flushWrites()
{
    if (m_master < 0) return;
    const ssize_t n = ::write(m_master, m_pending.constData(), size_t(m_pending.size()));
    if (n > 0) m_pending.remove(0, n);
    if (m_pending.isEmpty() && m_writeNotifier) m_writeNotifier->setEnabled(false);
}

void TerminalView::childGone()
{
    if (m_readNotifier) { m_readNotifier->setEnabled(false); m_readNotifier->deleteLater(); }
    if (m_writeNotifier) { m_writeNotifier->setEnabled(false); m_writeNotifier->deleteLater(); }
    if (m_master >= 0) { ::close(m_master); m_master = -1; }
    if (m_child <= 0) return;
    const pid_t pid = m_child;
    m_child = -1;
    int status = 0;
    int code = 0;
    if (waitpid(pid, &status, WNOHANG) == pid) code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    else {
        // Still running without its terminal: ask it to stop, reap it later
        kill(pid, SIGHUP);
        QTimer::singleShot(2000, [pid] { if (waitpid(pid, nullptr, WNOHANG) == 0) { kill(pid, SIGKILL); waitpid(pid, nullptr, 0); } });
    }
    emit runningChanged();
    emit finished(code);
}

void TerminalView::terminate()
{
    if (m_child <= 0) return;
    // Hanging up the terminal stops the shell and what it runs, as when a
    // terminal window closes anywhere else.
    kill(m_child, SIGHUP);
    childGone();
}

bool TerminalView::busy() const
{
    if (m_master < 0 || m_child <= 0) return false;
    const pid_t fg = tcgetpgrp(m_master);
    return fg > 0 && fg != m_child;
}

QString TerminalView::foregroundName() const
{
    if (m_master < 0) return {};
    const pid_t fg = tcgetpgrp(m_master);
    QFile comm(QStringLiteral("/proc/%1/comm").arg(fg));
    if (fg <= 0 || !comm.open(QIODevice::ReadOnly)) return {};
    return QString::fromLocal8Bit(comm.readAll().trimmed());
}

// ---- libvterm ----------------------------------------------------------------------

int TerminalView::onDamage(VTermRect rect, void *user)
{
    auto *v = static_cast<TerminalView *>(user);
    v->repaintLines(v->firstScreenLine() + rect.start_row, v->firstScreenLine() + rect.end_row - 1);
    return 1;
}

int TerminalView::onMoveCursor(VTermPos pos, VTermPos oldpos, int visible, void *user)
{
    auto *v = static_cast<TerminalView *>(user);
    v->repaintLine(v->firstScreenLine() + oldpos.row);
    v->repaintLine(v->firstScreenLine() + v->m_cursor.row);
    v->m_cursor = pos;
    v->m_cursorVisible = visible;
    v->resetBlink();
    return 1;
}

int TerminalView::onSetTermProp(VTermProp prop, VTermValue *val, void *user)
{
    auto *v = static_cast<TerminalView *>(user);
    switch (prop) {
    case VTERM_PROP_TITLE:
        if (val->string.initial) v->m_titleBuf.clear();
        // Only the first 200 characters are shown: keep no more than that's worth
        // (a program could otherwise send a title without end)
        if (v->m_titleBuf.size() < 4096)
            v->m_titleBuf.append(val->string.str, qsizetype(std::min<size_t>(val->string.len, size_t(4096 - v->m_titleBuf.size()))));
        if (val->string.final) {
            // Titles come from programs: one line, printable, not too long
            QString t = QString::fromUtf8(v->m_titleBuf).simplified().left(200);
            t.removeIf([](QChar c) { return c.category() == QChar::Other_Control; });
            if (t != v->m_title) { v->m_title = t; emit v->titleChanged(); }
        }
        break;
    case VTERM_PROP_CURSORVISIBLE: v->m_cursorVisible = val->boolean; v->repaintCursor(); break;
    case VTERM_PROP_CURSORBLINK: v->m_cursorBlinkWanted = val->boolean; v->resetBlink(); break;
    case VTERM_PROP_CURSORSHAPE: v->m_appCursorShape = val->number; v->repaintCursor(); break;
    case VTERM_PROP_MOUSE: v->m_mouseMode = val->number; break;
    case VTERM_PROP_ALTSCREEN:
        // libvterm still has the screen being left as the current one: it keeps
        // its rows while the other is shown and is resized with it (see unwrapTopRow)
        v->unwrapTopRow();
        v->m_altScreen = val->boolean;
        v->setScrollOffset(0);
        v->repaintAll();
        break;
    default: break;
    }
    return 1;
}

int TerminalView::onBell(void *user)
{
    emit static_cast<TerminalView *>(user)->bell();
    // Visual alerts (Control Panel › Accessibility › Hearing): the shell
    // flashes this window or the screen if the person asked for that. At
    // most a few times a second, however fast a program rings
    static QElapsedTimer last;
    if (!last.isValid() || last.elapsed() > 300) {
        last.start();
        QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Shell"), QStringLiteral("/org/zirah/Shell"),
                                                        QStringLiteral("org.zirah.Shell"), QStringLiteral("Alert"));
        m.setArguments({QStringLiteral("org.zirah.Terminal")});
        m.setAutoStartService(false);
        QDBusConnection::sessionBus().call(m, QDBus::NoBlock);
    }
    return 1;
}

int TerminalView::onPushLine(int cols, const VTermScreenCell *cells, void *user)
{
    auto *v = static_cast<TerminalView *>(user);
    int used = cols;
    while (used > 0 && isBlank(cells[used - 1])) --used;   // trailing blanks take no memory
    Line line;
    line.cells = QList<VTermScreenCell>(cells, cells + used);
    v->m_scrollback.append(std::move(line));
    if (v->m_scrollback.size() > v->m_maxScrollback) {
        v->m_scrollback.removeFirst();
        ++v->m_dropped;
    }
    // Reading back through the history: keep the view where it is
    if (v->m_scrollOffset > 0) v->m_scrollOffset = qMin(v->m_scrollOffset + 1, int(v->m_scrollback.size()));
    v->m_scrollDirty = true;
    v->repaintAll();   // the screen's lines moved up
    return 1;
}

int TerminalView::onPopLine(int cols, VTermScreenCell *cells, void *user)
{
    auto *v = static_cast<TerminalView *>(user);
    if (v->m_scrollback.isEmpty()) return 0;
    Line line = v->m_scrollback.takeLast();
    // A row comes back as wide as the screen was before the resize, and libvterm
    // copies no more of it than that. A line kept from a wider screen gives back
    // its last part and keeps the rest in the history for the row above, so
    // nothing is cut off; it stays wrapped at that width.
    if (cols > 0 && line.cells.size() > cols) {
        const qsizetype keep = ((line.cells.size() - 1) / cols) * cols;
        Line rest;
        rest.cells = line.cells.first(keep);
        v->m_scrollback.append(std::move(rest));
        line.cells.remove(0, keep);
        if (isContinuation(line.cells.first())) line.cells.first() = blankCell();   // a wide character's right half
    }
    for (int i = 0; i < cols; ++i) cells[i] = i < line.cells.size() ? line.cells.at(i) : blankCell();
    v->m_scrollOffset = qMin(v->m_scrollOffset, int(v->m_scrollback.size()));
    v->m_scrollDirty = true;
    v->repaintAll();
    return 1;
}

int TerminalView::onClearScrollback(void *user)
{
    auto *v = static_cast<TerminalView *>(user);
    v->m_dropped += v->m_scrollback.size();
    v->m_scrollback.clear();
    v->m_scrollOffset = 0;
    v->m_scrollDirty = true;
    v->repaintAll();
    return 1;
}

int TerminalView::onOsc(int command, VTermStringFragment frag, void *user)
{
    if (command != 7) return 0;   // OSC 7: the shell's current folder, as a file:// URL
    auto *v = static_cast<TerminalView *>(user);
    if (frag.initial) v->m_oscBuf.clear();
    if (v->m_oscBuf.size() < 8192) v->m_oscBuf.append(frag.str, qsizetype(frag.len));
    if (frag.final) {
        const QUrl url(QString::fromUtf8(v->m_oscBuf));
        // file://HOST/folder: with the host in it, toLocalFile() would say
        // //HOST/folder. Another computer's, or a box's, folder isn't one here.
        const QString host = url.host();
        const bool here = host.isEmpty() || host == QLatin1String("localhost") || host.compare(QSysInfo::machineHostName(), Qt::CaseInsensitive) == 0;
        const QString dir = url.scheme() == QLatin1String("file") && here ? url.path() : QString();
        if (!dir.isEmpty() && dir != v->m_cwd) { v->m_cwd = dir; emit v->workingDirectoryChanged(); }
    }
    return 1;
}

void TerminalView::onOutput(const char *s, size_t len, void *user)
{
    static_cast<TerminalView *>(user)->writePty(QByteArray(s, qsizetype(len)));
}

// ---- reading the buffer ---------------------------------------------------------------

VTermScreenCell TerminalView::cellAt(qint64 line, int col) const
{
    const qint64 first = firstScreenLine();
    if (line >= first) {
        VTermScreenCell c = blankCell();
        const VTermPos pos{int(line - first), col};
        if (pos.row < m_rows && col < m_cols) vterm_screen_get_cell(m_screen, pos, &c);
        return c;
    }
    const qint64 i = line - m_dropped;
    if (i < 0 || i >= m_scrollback.size()) return blankCell();
    const Line &l = m_scrollback.at(i);
    return col < l.cells.size() ? l.cells.at(col) : blankCell();
}

QColor TerminalView::resolve(VTermColor c, bool isFg) const
{
    if (isFg && VTERM_COLOR_IS_DEFAULT_FG(&c)) return m_fg;
    if (!isFg && VTERM_COLOR_IS_DEFAULT_BG(&c)) return m_bg;
    if (m_monochrome) {
        // Dark colours draw black, everything else white
        VTermColor rgb = c;
        vterm_screen_convert_color_to_rgb(m_screen, &rgb);
        const qreal luma = 0.299 * rgb.rgb.red + 0.587 * rgb.rgb.green + 0.114 * rgb.rgb.blue;
        return luma < 48 ? QColor(Qt::black) : QColor(Qt::white);
    }
    if (VTERM_COLOR_IS_INDEXED(&c)) {
        int i = c.indexed.idx;
        if (i < 16) return i < m_palette.size() ? m_palette.at(i) : m_fg;
        if (i < 232) {
            static const int steps[6] = {0, 95, 135, 175, 215, 255};
            i -= 16;
            return QColor(steps[i / 36], steps[(i / 6) % 6], steps[i % 6]);
        }
        const int g = 8 + (i - 232) * 10;
        return QColor(g, g, g);
    }
    return QColor(c.rgb.red, c.rgb.green, c.rgb.blue);
}

QString TerminalView::lineText(qint64 line) const
{
    QString s;
    for (int col = 0; col < m_cols; ++col) {
        const VTermScreenCell c = cellAt(line, col);
        if (isContinuation(c)) continue;
        s += c.chars[0] ? cellText(c) : QStringLiteral(" ");
    }
    return s;
}

QString TerminalView::textBetween(Pos a, Pos b) const
{
    if (b < a) std::swap(a, b);
    QStringList lines;
    for (qint64 line = a.line; line <= b.line; ++line) {
        const int from = line == a.line ? a.col : 0;
        const int to = line == b.line ? b.col : m_cols;
        QString s;
        for (int col = from; col < to && col < m_cols; ++col) {
            const VTermScreenCell c = cellAt(line, col);
            if (isContinuation(c)) continue;
            s += c.chars[0] ? cellText(c) : QStringLiteral(" ");
        }
        while (s.endsWith(' ')) s.chop(1);
        lines << s;
    }
    return lines.join('\n');
}

TerminalView::Pos TerminalView::posAt(const QPointF &p) const
{
    int col = qBound(0, int(std::round((p.x() - m_padding) / m_cellW)), m_cols);
    const int row = qBound(0, int(std::floor((p.y() - m_padding) / m_cellH)), m_rows - 1);
    const qint64 line = topVisibleLine() + row;
    // A line with right-to-left words: the column drawn under the pointer, and
    // its edge nearer the pointer (a right-to-left cell starts at its right)
    QList<VTermScreenCell> cells(m_cols);
    for (int c = 0; c < m_cols; ++c) cells[c] = cellAt(line, c);
    const Order order = lineOrder(line, cells);
    if (order.rtl) {
        const qreal fx = (p.x() - m_padding) / m_cellW;
        const int v = qBound(0, int(std::floor(fx)), m_cols - 1);
        const int c = order.logical.at(v);
        const bool rightHalf = fx - v >= 0.5;
        col = rightHalf != bool(order.level.at(c) & 1) ? c + 1 : c;
    }
    return {line, col};
}

// ---- right to left -------------------------------------------------------------------------
//
// libvterm keeps a line as it was typed (logical order), like every terminal.
// A line holding Urdu, Pashto or other right-to-left words is shown through
// the Unicode bidi algorithm (fribidi, with Debian's other programs), as the
// terminal bidi recommendation's "implicit mode" says: the words read right to
// left where they are, and a line of right-to-left writing alone (cat of an
// Urdu text, an Urdu answer) is drawn from the right edge. Full-screen programs
// (vim, less, nano) lay out their own screens, so their lines stay left to
// right with the words turned in place. Programs see the same columns either way.

TerminalView::Order TerminalView::lineOrder(qint64 line, const QList<VTermScreenCell> &cells) const
{
    Order o;
    const int n = int(cells.size());
    bool any = false;
    for (const VTermScreenCell &c : cells)
        if (!isContinuation(c) && rightToLeftLetter(c.chars[0])) {
            any = true;
            break;
        }
    if (!any) return o;
    QList<FriBidiChar> text(n);
    for (int c = 0; c < n; ++c) {
        const VTermScreenCell &cell = cells.at(c);
        // A wide character's right half goes with its left half; empty cells are spaces
        if (isContinuation(cell)) text[c] = c > 0 ? text.at(c - 1) : FriBidiChar(' ');
        else text[c] = cell.chars[0] ? FriBidiChar(cell.chars[0]) : FriBidiChar(' ');
    }
    QList<FriBidiCharType> types(n);
    fribidi_get_bidi_types(text.constData(), n, types.data());
    bool left = false, right = false;
    for (FriBidiCharType t : types) {
        if (t == FRIBIDI_TYPE_LTR) left = true;
        else if (t == FRIBIDI_TYPE_RTL || t == FRIBIDI_TYPE_AL) right = true;
    }
    if (!right) return o;   // Arabic digits or marks alone
    QList<FriBidiBracketType> brackets(n);
    fribidi_get_bracket_types(text.constData(), n, types.constData(), brackets.data());
    const bool fullScreen = m_altScreen && line >= firstScreenLine();
    FriBidiParType base = !left && !fullScreen ? FRIBIDI_PAR_RTL : FRIBIDI_PAR_LTR;
    QList<FriBidiLevel> levels(n);
    if (!fribidi_get_par_embedding_levels_ex(types.constData(), brackets.constData(), n, &base, levels.data())) return o;
    QList<FriBidiStrIndex> map(n);
    for (int i = 0; i < n; ++i) map[i] = i;
    if (!fribidi_reorder_line(0, types.constData(), n, 0, base, levels.data(), nullptr, map.data())) return o;
    o.rtl = true;
    o.logical.resize(n);
    o.visual.resize(n);
    o.level.resize(n);
    for (int v = 0; v < n; ++v) {
        o.logical[v] = map.at(v);
        o.visual[map.at(v)] = v;
    }
    for (int c = 0; c < n; ++c) o.level[c] = char(levels.at(c));
    return o;
}

// Where a cell is drawn: its first column on screen (a wide character's two
// columns may have swapped)
qreal TerminalView::columnX(const Order &order, const QList<VTermScreenCell> &cells, int col) const
{
    if (!order.rtl || col < 0 || col >= order.visual.size()) return m_padding + col * m_cellW;
    int v = order.visual.at(col);
    const int w = col < cells.size() ? qMax(1, int(cells.at(col).width)) : 1;
    for (int i = 1; i < w && col + i < order.visual.size(); ++i) v = qMin(v, order.visual.at(col + i));
    return m_padding + v * m_cellW;
}

// The text of a line with right-to-left words. Each right-to-left word is
// shaped whole (its letters joined, Urdu's and Pashto's own letters, ligatures
// like لا) in Naskh and fitted to its cells, so the grid stays where programs
// think it is; everything else is drawn cell by cell where the order puts it.
void TerminalView::paintBidiText(QPainter *p, qint64 line, const QList<VTermScreenCell> &cells, const Order &order, qreal y,
                                 const std::function<QColor(int)> &colourAt) const
{
    Q_UNUSED(line)
    const int n = int(cells.size());
    auto lines = [&](const VTermScreenCell &cell, const QColor &fg, qreal x, qreal endX) {
        if (!cell.attrs.underline && !cell.attrs.strike) return;
        p->setPen(QPen(fg, 1));
        if (cell.attrs.underline) p->drawLine(QPointF(x, y + m_ascent + 2.5), QPointF(endX, y + m_ascent + 2.5));
        if (cell.attrs.strike) p->drawLine(QPointF(x, y + m_cellH / 2), QPointF(endX, y + m_cellH / 2));
    };
    auto empty = [](const VTermScreenCell &cell) { return !cell.chars[0] || cell.chars[0] == ' ' || cell.attrs.conceal; };
    int v = 0;
    while (v < n) {
        const int c = order.logical.at(v);
        const VTermScreenCell &cell = cells.at(c);
        if (isContinuation(cell)) {
            ++v;
            continue;
        }
        const QColor fg = colourAt(c);
        const int w = qMax(1, int(cell.width));
        if (empty(cell)) {
            const qreal x = columnX(order, cells, c);
            lines(cell, fg, x, x + m_cellW * w);
            ++v;
            continue;
        }
        if (!(order.level.at(c) & 1)) {
            // Left to right (Latin, digits, a path inside an Urdu line): cell by cell
            const qreal x = columnX(order, cells, c);
            p->setFont(cell.attrs.bold ? (cell.attrs.italic ? m_fontBoldItalic : m_fontBold) : (cell.attrs.italic ? m_fontItalic : m_font));
            p->setPen(fg);
            p->drawText(QPointF(x, y + m_ascent), cellText(cell));
            lines(cell, fg, x, x + m_cellW * w);
            ++v;
            continue;
        }
        // A right-to-left word: drawn columns [v, end), the logical cells before c
        int end = v + 1;
        while (end < n) {
            const int cc = order.logical.at(end);
            const VTermScreenCell &next = cells.at(cc);
            if (cc != order.logical.at(end - 1) - 1 || !(order.level.at(cc) & 1) || isContinuation(next) || empty(next)
                || next.attrs.bold != cell.attrs.bold || next.attrs.italic != cell.attrs.italic
                || next.attrs.underline != cell.attrs.underline || next.attrs.strike != cell.attrs.strike || colourAt(cc) != fg)
                break;
            ++end;
        }
        QString word;
        for (int i = order.logical.at(end - 1); i <= c; ++i) word += cellText(cells.at(i));
        QTextLayout layout(word, cell.attrs.bold ? m_rtlFontBold : m_rtlFont);
        QTextOption option(Qt::AlignLeft | Qt::AlignAbsolute);
        option.setTextDirection(Qt::RightToLeft);
        option.setWrapMode(QTextOption::NoWrap);
        layout.setTextOption(option);
        layout.beginLayout();
        QTextLine text = layout.createLine();
        layout.endLayout();
        const qreal x = m_padding + v * m_cellW, room = (end - v) * m_cellW;
        const qreal natural = text.isValid() ? text.naturalTextWidth() : 0;
        if (natural > 0) {
            // Fitted to the cells; a word much narrower or wider than its cells
            // keeps nearer its own shape, in the middle of them
            const qreal sx = qBound(0.6, room / natural, 1.4);
            p->save();
            p->setPen(fg);
            p->translate(x + (room - natural * sx) / 2, y + m_ascent - text.ascent());
            p->scale(sx, 1);
            text.draw(p, QPointF(0, 0));
            p->restore();
        }
        lines(cell, fg, x, x + room);
        v = end;
    }
}

void TerminalView::selectWordAt(Pos p)
{
    auto wordChar = [](const QString &s) {
        if (s.isEmpty()) return false;
        const QChar c = s.at(0);
        return c.isLetterOrNumber() || QStringLiteral("-_./~:@%+?=&#").contains(c);
    };
    const Shown before = shownSelection();
    const int col = qMin(p.col, m_cols - 1);
    if (!wordChar(cellText(cellAt(p.line, col)))) {
        m_selStart = {p.line, col};
        m_selEnd = {p.line, col + 1};
    } else {
        int from = col, to = col;
        while (from > 0 && wordChar(cellText(cellAt(p.line, from - 1)))) --from;
        while (to < m_cols - 1 && wordChar(cellText(cellAt(p.line, to + 1)))) ++to;
        m_selStart = {p.line, from};
        m_selEnd = {p.line, to + 1};
    }
    m_selActive = true;
    emit selectionChanged();
    repaintSelection(before);
}

// ---- drawing -----------------------------------------------------------------------------

void TerminalView::paintRow(QPainter *p, int r, qreal shift, qreal band) const
{
    if (r < 0 || r >= m_rows) return;
    p->setRenderHint(QPainter::TextAntialiasing, true);

    Pos selA = m_selStart, selB = m_selEnd;
    if (selB < selA) std::swap(selA, selB);
    const bool selecting = hasSelection();
    const bool showCursor = m_scrollOffset == 0 && m_cursorVisible && m_preedit.isEmpty();
    qreal cursorX = m_padding + m_cursor.col * m_cellW;

    {
        const qint64 line = topVisibleLine() + r;
        const qreal y = shift;   // the row's top, for text and lines; backgrounds fill 0 to band
        QList<VTermScreenCell> cells(m_cols);
        for (int c = 0; c < m_cols; ++c) cells[c] = cellAt(line, c);
        const QList<char> marks = matchMarks(line);
        auto markAt = [&marks](int col) { return col < marks.size() ? marks.at(col) : char(0); };
        // Right-to-left words: where each column is drawn (most lines: where it is)
        const Order order = lineOrder(line, cells);
        if (line == firstScreenLine() + m_cursor.row) cursorX = columnX(order, cells, m_cursor.col);
        // A cell's text colour: its own, the selection's, or dark on a find mark
        auto colourAt = [&](int c) {
            const VTermScreenCell &cell = cells.at(c);
            const bool selected = selecting && !(Pos{line, c} < selA) && Pos{line, c} < selB;
            QColor fg = cell.attrs.reverse ? resolve(cell.bg, false) : resolve(cell.fg, true);
            if (m_monochrome) {
                const QColor under = cell.attrs.reverse ? resolve(cell.fg, true) : resolve(cell.bg, false);
                const bool defaultUnder = !cell.attrs.reverse && VTERM_COLOR_IS_DEFAULT_BG(&cell.bg);
                if (!defaultUnder && under == fg) fg = under == QColor(Qt::white) ? QColor(Qt::black) : QColor(Qt::white);
            }
            if (selected && m_selText.isValid() && m_selText.alpha() > 0) fg = m_selText;
            if (!selected && markAt(c)) fg = QColor("#111111");   // dark type on the marks, in any scheme
            return fg;
        };

        // Backgrounds and selection
        for (int c = 0; c < m_cols; ++c) {
            const VTermScreenCell &cell = cells.at(c);
            if (isContinuation(cell)) continue;
            const int w = qMax(1, int(cell.width));
            const bool selected = selecting && !(Pos{line, c} < selA) && Pos{line, c} < selB;
            QColor bg = cell.attrs.reverse ? resolve(cell.fg, true) : resolve(cell.bg, false);
            const bool defaultBg = !cell.attrs.reverse && VTERM_COLOR_IS_DEFAULT_BG(&cell.bg);
            const QRectF rect(columnX(order, cells, c), 0, m_cellW * w, band);
            if (selected) p->fillRect(rect, m_selColor);
            else if (markAt(c)) p->fillRect(rect, markAt(c) == 2 ? QColor("#FF9E4F") : QColor("#F5CE7A"));
            else if (!defaultBg) p->fillRect(rect, bg);
        }

        // Text, in runs of the same style
        if (order.rtl) paintBidiText(p, line, cells, order, y, colourAt);
        int c = order.rtl ? m_cols : 0;
        while (c < m_cols) {
            const VTermScreenCell &first = cells.at(c);
            if (isContinuation(first) || !first.chars[0] || first.chars[0] == ' ' || first.attrs.conceal) {
                // Blanks still carry underline and strike-through
                if (first.attrs.underline || first.attrs.strike) {
                    const QColor fg = first.attrs.reverse ? resolve(first.bg, false) : resolve(first.fg, true);
                    p->setPen(QPen(fg, 1));
                    const qreal x = m_padding + c * m_cellW;
                    if (first.attrs.underline) p->drawLine(QPointF(x, y + m_ascent + 2.5), QPointF(x + m_cellW, y + m_ascent + 2.5));
                    if (first.attrs.strike) p->drawLine(QPointF(x, y + m_cellH / 2), QPointF(x + m_cellW, y + m_cellH / 2));
                }
                ++c;
                continue;
            }
            const bool selected = selecting && !(Pos{line, c} < selA) && Pos{line, c} < selB;
            const QColor fg = colourAt(c);
            const char mark = selected ? char(0) : markAt(c);
            const bool bold = first.attrs.bold, italic = first.attrs.italic;
            // Plain ASCII of one style is drawn as one string; anything else
            // cell by cell, so wide and fallback glyphs stay on the grid.
            QString run;
            const int start = c;
            const bool ascii = first.chars[0] < 0x7f && !first.chars[1] && first.width == 1;
            if (ascii) {
                while (c < m_cols) {
                    const VTermScreenCell &cell = cells.at(c);
                    const bool sel = selecting && !(Pos{line, c} < selA) && Pos{line, c} < selB;
                    if (!cell.chars[0] || cell.chars[0] >= 0x7f || cell.chars[1] || cell.width != 1
                        || cell.attrs.bold != first.attrs.bold || cell.attrs.italic != first.attrs.italic
                        || cell.attrs.underline != first.attrs.underline || cell.attrs.strike != first.attrs.strike
                        || cell.attrs.reverse != first.attrs.reverse || cell.attrs.conceal || sel != selected
                        || (sel ? char(0) : markAt(c)) != mark
                        || !vterm_color_is_equal(&cell.fg, &first.fg) || !vterm_color_is_equal(&cell.bg, &first.bg))
                        break;
                    run += QChar(char16_t(cell.chars[0]));
                    ++c;
                }
            } else {
                run = cellText(first);
                c += qMax(1, int(first.width));
            }
            p->setFont(bold ? (italic ? m_fontBoldItalic : m_fontBold) : (italic ? m_fontItalic : m_font));
            p->setPen(fg);
            const qreal x = m_padding + start * m_cellW;
            p->drawText(QPointF(x, y + m_ascent), run);
            const qreal endX = m_padding + c * m_cellW;
            if (first.attrs.underline) p->drawLine(QPointF(x, y + m_ascent + 2.5), QPointF(endX, y + m_ascent + 2.5));
            if (first.attrs.strike) p->drawLine(QPointF(x, y + m_cellH / 2), QPointF(endX, y + m_cellH / 2));
        }

        // Cursor
        if (showCursor && line == firstScreenLine() + m_cursor.row) {
            const VTermScreenCell cell = cells.value(m_cursor.col, blankCell());
            const int w = qMax(1, int(cell.width));
            const QRectF rect(cursorX, 0, m_cellW * w, band);
            const QString shape = m_appCursorShape == VTERM_PROP_CURSORSHAPE_BLOCK ? QStringLiteral("block")
                                : m_appCursorShape == VTERM_PROP_CURSORSHAPE_UNDERLINE ? QStringLiteral("underline")
                                : m_appCursorShape == VTERM_PROP_CURSORSHAPE_BAR_LEFT ? QStringLiteral("beam")
                                : m_cursorShape;
            if (!hasActiveFocus()) {
                p->setPen(QPen(m_cursorColor, 1));
                p->setBrush(Qt::NoBrush);
                p->drawRect(rect.adjusted(0.5, 0.5, -0.5, -0.5));
            } else if (m_blinkOn || !m_cursorBlinkWanted || !m_userBlink) {
                if (shape == "beam") p->fillRect(QRectF(rect.x(), rect.y() + 1, 2, rect.height() - 2), m_cursorColor);
                else if (shape == "underline") p->fillRect(QRectF(rect.x(), rect.bottom() - 2, rect.width(), 2), m_cursorColor);
                else {
                    p->fillRect(rect, m_cursorColor);
                    if (cell.chars[0] && cell.chars[0] != ' ') {
                        p->setFont(cell.attrs.bold ? m_fontBold : m_font);
                        p->setPen(m_cursorText);
                        p->drawText(QPointF(rect.x(), y + m_ascent), cellText(cell));
                    }
                }
            }
        }
    }

    // Text being composed with an input method, at the cursor
    if (!m_preedit.isEmpty() && m_scrollOffset == 0 && r == m_cursor.row) {
        const QRectF at(cursorX, 0, m_cellW * m_preedit.size(), band);
        p->fillRect(at, m_bg.alpha() < 255 ? QColor(m_bg.red(), m_bg.green(), m_bg.blue()) : m_bg);
        p->setFont(m_font);
        p->setPen(m_fg);
        p->drawText(QPointF(at.x(), shift + m_ascent), m_preedit);
        p->drawLine(QPointF(at.x(), at.bottom() - 1), QPointF(at.right(), at.bottom() - 1));
    }
}

// ---- keyboard ----------------------------------------------------------------------------

bool TerminalView::event(QEvent *e)
{
    if (e->type() == QEvent::ShortcutOverride) {
        // Keys belong to the program in the terminal, except Ctrl+Shift
        // combinations, Ctrl+Page Up/Down (tabs) and zoom, which the window uses.
        auto *k = static_cast<QKeyEvent *>(e);
        const auto m = k->modifiers();
        const bool ctrl = m & Qt::ControlModifier, shift = m & Qt::ShiftModifier;
        const int key = k->key();
        const bool forWindow = (ctrl && shift)
                            || (ctrl && (key == Qt::Key_PageUp || key == Qt::Key_PageDown))
                            || (ctrl && !shift && (key == Qt::Key_Equal || key == Qt::Key_Plus || key == Qt::Key_Minus || key == Qt::Key_0));
        if (!forWindow) { e->accept(); return true; }
    }
    return QQuickItem::event(e);
}

void TerminalView::keyPressEvent(QKeyEvent *e)
{
    const auto m = e->modifiers();
    if (m == Qt::ShiftModifier) {
        switch (e->key()) {
        case Qt::Key_PageUp: scrollBy(m_rows - 1); return;
        case Qt::Key_PageDown: scrollBy(-(m_rows - 1)); return;
        case Qt::Key_Insert: paste(); return;
        default: break;
        }
    }
    int mod = VTERM_MOD_NONE;
    if (m & Qt::ShiftModifier) mod |= VTERM_MOD_SHIFT;
    if (m & Qt::AltModifier) mod |= VTERM_MOD_ALT;
    if (m & Qt::ControlModifier) mod |= VTERM_MOD_CTRL;
    const auto vmod = VTermModifier(mod);
    const bool keypad = m & Qt::KeypadModifier;

    VTermKey key = VTERM_KEY_NONE;
    switch (e->key()) {
    case Qt::Key_Return: key = VTERM_KEY_ENTER; break;
    case Qt::Key_Enter: key = keypad ? VTERM_KEY_KP_ENTER : VTERM_KEY_ENTER; break;
    case Qt::Key_Tab: key = VTERM_KEY_TAB; break;
    case Qt::Key_Backtab: key = VTERM_KEY_TAB; break;
    case Qt::Key_Backspace: key = VTERM_KEY_BACKSPACE; break;
    case Qt::Key_Escape: key = VTERM_KEY_ESCAPE; break;
    case Qt::Key_Up: key = VTERM_KEY_UP; break;
    case Qt::Key_Down: key = VTERM_KEY_DOWN; break;
    case Qt::Key_Left: key = VTERM_KEY_LEFT; break;
    case Qt::Key_Right: key = VTERM_KEY_RIGHT; break;
    case Qt::Key_Insert: key = VTERM_KEY_INS; break;
    case Qt::Key_Delete: key = VTERM_KEY_DEL; break;
    case Qt::Key_Home: key = VTERM_KEY_HOME; break;
    case Qt::Key_End: key = VTERM_KEY_END; break;
    case Qt::Key_PageUp: key = VTERM_KEY_PAGEUP; break;
    case Qt::Key_PageDown: key = VTERM_KEY_PAGEDOWN; break;
    default:
        if (e->key() >= Qt::Key_F1 && e->key() <= Qt::Key_F35) key = VTermKey(VTERM_KEY_FUNCTION(e->key() - Qt::Key_F1 + 1));
        break;
    }

    auto typed = [this] {
        if (m_scrollOffset) setScrollOffset(0);
        resetBlink();   // lit, and blinking again if it had stopped
        if (hasSelection()) {
            const Shown before = shownSelection();
            m_selActive = false;
            emit selectionChanged();
            repaintSelection(before);
        }
        scheduleUpdate();
    };
    if (key != VTERM_KEY_NONE) {
        const VTermModifier km = e->key() == Qt::Key_Backtab ? VTermModifier(vmod | VTERM_MOD_SHIFT) : vmod;
        vterm_keyboard_key(m_vt, key, km);
        typed();
        return;
    }
    if ((m & Qt::ControlModifier) && e->key() >= Qt::Key_A && e->key() <= Qt::Key_Z) {
        vterm_keyboard_unichar(m_vt, uint32_t('a' + (e->key() - Qt::Key_A)), vmod);
        typed();
        return;
    }
    const QString text = e->text();
    if (text.isEmpty()) { e->ignore(); return; }
    for (char32_t ch : text.toUcs4()) {
        if (ch < 0x20 || ch == 0x7f) {
            // Already a control character (Ctrl+[ and friends): send as is
            QByteArray b;
            if (m & Qt::AltModifier) b += '\x1b';
            b += char(ch);
            writePty(b);
        } else {
            // Ctrl only combines with letters; Shift is already in the character
            vterm_keyboard_unichar(m_vt, uint32_t(ch), VTermModifier(mod & VTERM_MOD_ALT));
        }
    }
    typed();
}

void TerminalView::inputMethodEvent(QInputMethodEvent *e)
{
    if (!e->commitString().isEmpty()) {
        for (char32_t ch : e->commitString().toUcs4()) vterm_keyboard_unichar(m_vt, uint32_t(ch), VTERM_MOD_NONE);
        if (m_scrollOffset) setScrollOffset(0);
    }
    m_preedit = e->preeditString();
    e->accept();
    repaintCursor();
}

QVariant TerminalView::inputMethodQuery(Qt::InputMethodQuery query) const
{
    switch (query) {
    case Qt::ImEnabled: return true;
    case Qt::ImCursorRectangle: {
        // Where the cursor is drawn, also on a line with right-to-left words
        const qint64 line = firstScreenLine() + m_cursor.row;
        QList<VTermScreenCell> cells(m_cols);
        for (int c = 0; c < m_cols; ++c) cells[c] = cellAt(line, c);
        const qreal x = columnX(lineOrder(line, cells), cells, m_cursor.col);
        return QRectF(x, m_padding + m_cursor.row * m_cellH, m_cellW, m_cellH);
    }
    case Qt::ImHints:
        return int(Qt::ImhNoAutoUppercase | Qt::ImhNoPredictiveText | Qt::ImhPreferLatin);
    case Qt::ImFont: return m_font;
    default: return QQuickItem::inputMethodQuery(query);
    }
}

void TerminalView::sendText(const QString &text)
{
    for (char32_t ch : text.toUcs4()) vterm_keyboard_unichar(m_vt, uint32_t(ch), VTERM_MOD_NONE);
}

// ---- mouse ---------------------------------------------------------------------------------

bool TerminalView::mouseReporting(Qt::KeyboardModifiers mods) const
{
    // Shift always selects, even in programs that use the mouse
    return m_mouseMode != VTERM_PROP_MOUSE_NONE && !(mods & Qt::ShiftModifier) && m_scrollOffset == 0;
}

static int vtermButton(Qt::MouseButton b)
{
    switch (b) {
    case Qt::LeftButton: return 1;
    case Qt::MiddleButton: return 2;
    case Qt::RightButton: return 3;
    default: return 0;
    }
}

static VTermModifier vtermMods(Qt::KeyboardModifiers m)
{
    int mod = VTERM_MOD_NONE;
    if (m & Qt::ShiftModifier) mod |= VTERM_MOD_SHIFT;
    if (m & Qt::AltModifier) mod |= VTERM_MOD_ALT;
    if (m & Qt::ControlModifier) mod |= VTERM_MOD_CTRL;
    return VTermModifier(mod);
}

void TerminalView::mousePressEvent(QMouseEvent *e)
{
    forceActiveFocus(Qt::MouseFocusReason);
    const Pos at = posAt(e->position());
    if (mouseReporting(e->modifiers())) {
        const int row = int(at.line - firstScreenLine());
        vterm_mouse_move(m_vt, row, qMin(at.col, m_cols - 1), vtermMods(e->modifiers()));
        vterm_mouse_button(m_vt, vtermButton(e->button()), true, vtermMods(e->modifiers()));
        m_mouseButtonDown = vtermButton(e->button());
        e->accept();
        return;
    }
    if (e->button() == Qt::RightButton) { e->ignore(); return; }   // the window's menu
    if (e->button() == Qt::MiddleButton) {
        // Paste the primary selection, as on other Linux desktops
        const QString text = QGuiApplication::clipboard()->text(QClipboard::Selection);
        if (!text.isEmpty()) {
            QString clean = text;
            clean.remove(QChar(0x1b));
            clean.replace(QLatin1String("\r\n"), QLatin1String("\r")).replace('\n', '\r');
            vterm_keyboard_start_paste(m_vt);
            sendText(clean);
            vterm_keyboard_end_paste(m_vt);
        }
        e->accept();
        return;
    }
    if (e->button() != Qt::LeftButton) { e->ignore(); return; }
    const bool quick = m_lastClick.isValid() && m_lastClick.elapsed() < QGuiApplication::styleHints()->mouseDoubleClickInterval();
    m_clickCount = quick ? m_clickCount + 1 : 1;
    m_lastClick.restart();
    const Shown before = shownSelection();
    if (m_clickCount >= 3) {
        // Triple click: the whole line
        m_selStart = {at.line, 0};
        m_selEnd = {at.line, m_cols};
        m_selActive = true;
        m_selecting = false;
        emit selectionChanged();
        repaintSelection(before);
        e->accept();
        return;
    }
    m_selAnchor = at;
    m_selStart = m_selEnd = at;
    m_selActive = true;
    m_selecting = true;
    emit selectionChanged();
    repaintSelection(before);
    e->accept();
}

void TerminalView::mouseDoubleClickEvent(QMouseEvent *e)
{
    if (mouseReporting(e->modifiers())) { mousePressEvent(e); return; }
    if (e->button() != Qt::LeftButton) { e->ignore(); return; }
    m_clickCount = 2;
    m_lastClick.restart();
    m_selecting = false;
    selectWordAt(posAt(e->position()));
    e->accept();
}

void TerminalView::mouseMoveEvent(QMouseEvent *e)
{
    if (m_mouseButtonDown) {
        if (m_mouseMode >= VTERM_PROP_MOUSE_DRAG) {
            const Pos at = posAt(e->position());
            vterm_mouse_move(m_vt, int(at.line - firstScreenLine()), qMin(at.col, m_cols - 1), vtermMods(e->modifiers()));
        }
        return;
    }
    if (!m_selecting) return;
    // Dragging past the top or bottom scrolls
    if (e->position().y() < 0) scrollBy(1);
    else if (e->position().y() > height()) scrollBy(-1);
    const Shown before = shownSelection();
    m_selEnd = posAt(e->position());
    emit selectionChanged();
    repaintSelection(before);
}

void TerminalView::mouseReleaseEvent(QMouseEvent *e)
{
    if (m_mouseButtonDown) {
        const Pos at = posAt(e->position());
        vterm_mouse_move(m_vt, int(at.line - firstScreenLine()), qMin(at.col, m_cols - 1), vtermMods(e->modifiers()));
        vterm_mouse_button(m_vt, m_mouseButtonDown, false, vtermMods(e->modifiers()));
        m_mouseButtonDown = 0;
        return;
    }
    m_selecting = false;
    // A selection also goes to the primary selection (middle-click paste)
    if (hasSelection()) QGuiApplication::clipboard()->setText(textBetween(m_selStart, m_selEnd), QClipboard::Selection);
    else if (m_selActive) {
        const Shown before = shownSelection();
        m_selActive = false;
        emit selectionChanged();
        repaintSelection(before);
    }
}

void TerminalView::wheelEvent(QWheelEvent *e)
{
    const qreal steps = e->pixelDelta().y() != 0 ? e->pixelDelta().y() / m_cellH : e->angleDelta().y() / 120.0 * 3;
    m_wheelRest += steps;
    const int lines = int(m_wheelRest);
    m_wheelRest -= lines;
    if (lines == 0) { e->accept(); return; }
    if (mouseReporting(e->modifiers())) {
        const Pos at = posAt(e->position());
        vterm_mouse_move(m_vt, int(at.line - firstScreenLine()), qMin(at.col, m_cols - 1), vtermMods(e->modifiers()));
        for (int i = 0; i < qAbs(lines); ++i) vterm_mouse_button(m_vt, lines > 0 ? 4 : 5, true, vtermMods(e->modifiers()));
    } else if (m_altScreen) {
        // Full-screen programs without mouse support (less, man): arrow keys
        for (int i = 0; i < qAbs(lines); ++i) vterm_keyboard_key(m_vt, lines > 0 ? VTERM_KEY_UP : VTERM_KEY_DOWN, VTERM_MOD_NONE);
    } else {
        scrollBy(lines);
    }
    e->accept();
}

void TerminalView::focusInEvent(QFocusEvent *e)
{
    QQuickItem::focusInEvent(e);
    vterm_state_focus_in(vterm_obtain_state(m_vt));
    resetBlink();
}

void TerminalView::focusOutEvent(QFocusEvent *e)
{
    QQuickItem::focusOutEvent(e);
    vterm_state_focus_out(vterm_obtain_state(m_vt));
    resetBlink();
}

// ---- actions ---------------------------------------------------------------------------------

void TerminalView::copy()
{
    if (hasSelection()) QGuiApplication::clipboard()->setText(textBetween(m_selStart, m_selEnd));
}

void TerminalView::paste()
{
    QString text = QGuiApplication::clipboard()->text();
    if (text.isEmpty()) return;
    // Escape characters could end the paste early and run what follows as
    // commands; a terminal never needs them from the clipboard.
    text.remove(QChar(0x1b));
    text.replace(QLatin1String("\r\n"), QLatin1String("\r")).replace('\n', '\r');
    if (m_scrollOffset) setScrollOffset(0);
    vterm_keyboard_start_paste(m_vt);
    sendText(text);
    vterm_keyboard_end_paste(m_vt);
}

void TerminalView::selectAll()
{
    const Shown before = shownSelection();
    m_selStart = {m_dropped, 0};
    m_selEnd = {firstScreenLine() + m_rows - 1, m_cols};
    m_selActive = true;
    emit selectionChanged();
    repaintSelection(before);
}

void TerminalView::clearScrollback()
{
    onClearScrollback(this);   // repaints everything
    m_selActive = false;
    emit selectionChanged();
}

// ---- find ------------------------------------------------------------------------------------

QList<char> TerminalView::matchMarks(qint64 line) const
{
    QList<char> marks;
    for (int i = 0; i < m_matches.size(); ++i) {
        const Match &m = m_matches.at(i);
        if (m.line != line) continue;
        if (marks.isEmpty()) marks.resize(m_cols, 0);
        for (int col = qMax(0, m.from); col < qMin(m.to, m_cols); ++col) marks[col] = i == m_matchIndex ? 2 : 1;
    }
    return marks;
}

void TerminalView::scrollToLine(qint64 line)
{
    // Show the line about a third of the way down, if it's off the screen
    const qint64 top = topVisibleLine();
    if (line >= top && line < top + m_rows) return;
    const qint64 wantTop = qMax<qint64>(m_dropped, line - m_rows / 3);
    setScrollOffset(int(qBound<qint64>(0, firstScreenLine() - wantTop, m_scrollback.size())));
}

void TerminalView::find(const QString &text, bool backward, bool matchCase)
{
    const Match previous = m_matchIndex >= 0 && m_matchIndex < m_matches.size() ? m_matches.at(m_matchIndex) : Match{-1, 0, 0};
    const bool again = text == m_findText && previous.line >= 0;
    m_findText = text;
    m_matches.clear();
    m_matchIndex = -1;
    if (!text.isEmpty()) {
        const Qt::CaseSensitivity cs = matchCase ? Qt::CaseSensitive : Qt::CaseInsensitive;
        const qint64 last = firstScreenLine() + m_rows;
        for (qint64 line = m_dropped; line < last && m_matches.size() < 10000; ++line) {
            // The line's text, and which column each character came from
            QString s;
            QList<int> colOf;
            for (int col = 0; col < m_cols; ++col) {
                const VTermScreenCell c = cellAt(line, col);
                if (isContinuation(c)) continue;
                const QString t = c.chars[0] ? cellText(c) : QStringLiteral(" ");
                for (int k = 0; k < t.size(); ++k) colOf << col;
                s += t;
            }
            colOf << m_cols;
            for (int at = s.indexOf(text, 0, cs); at >= 0; at = s.indexOf(text, at + qMax<qsizetype>(1, text.size()), cs)) {
                const int from = colOf.value(at, m_cols);
                const int endChar = int(at + text.size());
                const int to = endChar < colOf.size() - 1 ? colOf.value(endChar) : m_cols;
                m_matches << Match{line, from, qMax(from + 1, to)};
            }
        }
    }
    if (!m_matches.isEmpty()) {
        int at = -1;
        if (again) {
            for (int i = 0; i < m_matches.size(); ++i)
                if (m_matches.at(i).line == previous.line && m_matches.at(i).from == previous.from) { at = i; break; }
        }
        if (at >= 0) {
            at = backward ? (at - 1 + int(m_matches.size())) % int(m_matches.size()) : (at + 1) % int(m_matches.size());
        } else {
            // A new search: the last match on the screen or above it (the most
            // recent output), going back from there
            const qint64 bottom = topVisibleLine() + m_rows;
            at = int(m_matches.size()) - 1;
            for (int i = int(m_matches.size()) - 1; i >= 0; --i)
                if (m_matches.at(i).line < bottom) { at = i; break; }
        }
        m_matchIndex = at;
        scrollToLine(m_matches.at(at).line);
    }
    emit matchesChanged();
    repaintAll();
}

QVariantList TerminalView::matchFractions() const
{
    QVariantList out;
    const double total = double(m_scrollback.size() + m_rows);
    if (total <= 0) return out;
    double last = -1;
    for (int i = 0; i < m_matches.size(); ++i) {
        const double f = qBound(0.0, double(m_matches.at(i).line - m_dropped) / total, 1.0);
        // One mark per few thousandths of the track; the current match always gets its own
        if (i != m_matchIndex && last >= 0 && f - last < 0.004) continue;
        out << QVariantMap{{"at", f}, {"current", i == m_matchIndex}};
        last = f;
        if (out.size() >= 300) break;
    }
    return out;
}

void TerminalView::clearFind()
{
    m_findText.clear();
    if (m_matches.isEmpty() && m_matchIndex < 0) return;
    m_matches.clear();
    m_matchIndex = -1;
    emit matchesChanged();
    repaintAll();
}

void TerminalView::scrollBy(int lines) { setScrollOffset(m_scrollOffset + lines); }
void TerminalView::scrollToBottom() { setScrollOffset(0); }

void TerminalView::setScrollOffset(int lines)
{
    lines = qBound(0, lines, int(m_scrollback.size()));
    if (lines == m_scrollOffset) return;
    m_scrollOffset = lines;
    emit scrollChanged();
    repaintAll();
}
