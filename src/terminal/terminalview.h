#pragma once
// One terminal: a shell (or a command) on a pseudo-terminal, emulated by
// libvterm (the xterm-compatible engine Neovim uses), drawn by Zirah in the
// theme's colours and font. Scrollback, selection, copy and paste, mouse
// reporting for programs that ask for it, and the title and folder that the
// shell reports.
//
// Each row of the screen is an item of its own (TerminalRow, in the .cpp), so
// typing, output on one line or the cursor blinking repaints only the rows
// that changed. As one painted surface every keystroke repainted the whole
// view, and without a GPU the compositor then redrew all of it on one core:
// about 200 ms a keystroke on a 3420x2147 screen, late enough that held-key
// repeat started while typing normally (11 Dec 2026).
#include <QColor>
#include <QElapsedTimer>
#include <QFont>
#include <QList>
#include <QPointer>
#include <QQuickItem>
#include <QSocketNotifier>
#include <QTimer>
#include <QVariantList>
#include <functional>
#include <vterm.h>

class QPainter;
class QQuickPaintedItem;

class TerminalView : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
    // Look
    Q_PROPERTY(QString fontFamily READ fontFamily WRITE setFontFamily NOTIFY lookChanged)
    Q_PROPERTY(int fontSize READ fontSize WRITE setFontSize NOTIFY lookChanged)
    Q_PROPERTY(qreal lineHeight READ lineHeight WRITE setLineHeight NOTIFY lookChanged)
    Q_PROPERTY(QColor foreground READ foreground WRITE setForeground NOTIFY lookChanged)
    Q_PROPERTY(QColor background READ background WRITE setBackground NOTIFY lookChanged)
    Q_PROPERTY(QColor cursorColor READ cursorColor WRITE setCursorColor NOTIFY lookChanged)
    Q_PROPERTY(QColor cursorText READ cursorText WRITE setCursorText NOTIFY lookChanged)
    Q_PROPERTY(QColor selectionColor READ selectionColor WRITE setSelectionColor NOTIFY lookChanged)
    Q_PROPERTY(QColor selectionText READ selectionText WRITE setSelectionText NOTIFY lookChanged)   // invalid: keep text colours
    Q_PROPERTY(QVariantList palette READ palette WRITE setPalette NOTIFY lookChanged)              // 16 colours
    Q_PROPERTY(QString cursorShape READ cursorShape WRITE setCursorShape NOTIFY lookChanged)       // block, beam, underline
    Q_PROPERTY(int padding READ padding WRITE setPadding NOTIFY lookChanged)
    // False: cells with the default background are left for the window to draw (rounded, translucent)
    Q_PROPERTY(bool fillBackground READ fillBackground WRITE setFillBackground NOTIFY lookChanged)
    // One bit: every colour becomes black or white (the Mono theme)
    Q_PROPERTY(bool monochrome READ monochrome WRITE setMonochrome NOTIFY lookChanged)
    // Settings › Blinking cursor (a program can still ask for a steady one)
    Q_PROPERTY(bool cursorBlink READ cursorBlink WRITE setCursorBlink NOTIFY lookChanged)
    // Settings › Scrollback: lines kept above the screen
    Q_PROPERTY(int scrollbackLimit READ scrollbackLimit WRITE setScrollbackLimit NOTIFY lookChanged)
    // Find: every match is marked; matchIndex is the current one (-1: none)
    Q_PROPERTY(int matchCount READ matchCount NOTIFY matchesChanged)
    Q_PROPERTY(int matchIndex READ matchIndex NOTIFY matchesChanged)
    // State
    Q_PROPERTY(QString title READ title NOTIFY titleChanged)
    Q_PROPERTY(QString workingDirectory READ workingDirectory NOTIFY workingDirectoryChanged)
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(int columns READ columns NOTIFY sizeChanged)
    Q_PROPERTY(int rows READ rows NOTIFY sizeChanged)
    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY selectionChanged)
    Q_PROPERTY(int scrollback READ scrollback NOTIFY scrollChanged)        // lines above the screen
    Q_PROPERTY(int scrollOffset READ scrollOffset WRITE setScrollOffset NOTIFY scrollChanged)   // lines scrolled back

  public:
    explicit TerminalView(QQuickItem *parent = nullptr);
    ~TerminalView() override;

    /** Draws row `row` of the view (0 is the top) in its item: the row's top is
     *  `shift` below the item's, and its backgrounds fill `band` from the item's top
     *  (down to where the next row's item starts). */
    void paintRow(QPainter *painter, int row, qreal shift, qreal band) const;

    QString fontFamily() const { return m_fontFamily; }
    void setFontFamily(const QString &f);
    int fontSize() const { return m_fontSize; }
    void setFontSize(int px);
    qreal lineHeight() const { return m_lineHeight; }
    void setLineHeight(qreal h);
    QColor foreground() const { return m_fg; }
    void setForeground(const QColor &c);
    QColor background() const { return m_bg; }
    void setBackground(const QColor &c);
    QColor cursorColor() const { return m_cursorColor; }
    void setCursorColor(const QColor &c);
    QColor cursorText() const { return m_cursorText; }
    void setCursorText(const QColor &c);
    QColor selectionColor() const { return m_selColor; }
    void setSelectionColor(const QColor &c);
    QColor selectionText() const { return m_selText; }
    void setSelectionText(const QColor &c);
    QVariantList palette() const;
    void setPalette(const QVariantList &colors);
    QString cursorShape() const { return m_cursorShape; }
    void setCursorShape(const QString &s);
    int padding() const { return m_padding; }
    void setPadding(int p);
    bool fillBackground() const { return m_fillBackground; }
    void setFillBackground(bool on);
    bool monochrome() const { return m_monochrome; }
    void setMonochrome(bool on);
    bool cursorBlink() const { return m_userBlink; }
    void setCursorBlink(bool on);
    int scrollbackLimit() const { return m_maxScrollback; }
    void setScrollbackLimit(int lines);
    int matchCount() const { return int(m_matches.size()); }
    int matchIndex() const { return m_matchIndex; }

    QString title() const { return m_title; }
    QString workingDirectory() const { return m_cwd; }
    bool running() const { return m_child > 0; }
    int columns() const { return m_cols; }
    int rows() const { return m_rows; }
    bool hasSelection() const { return m_selActive && m_selStart != m_selEnd; }
    int scrollback() const { return m_scrollback.size(); }
    int scrollOffset() const { return m_scrollOffset; }
    void setScrollOffset(int lines);

    /** Start the person's shell (or `command`) in `directory`. */
    Q_INVOKABLE bool start(const QString &directory = QString(), const QStringList &command = {});
    /** True when a program other than the shell is in the foreground (closing would stop it). */
    Q_INVOKABLE bool busy() const;
    Q_INVOKABLE QString foregroundName() const;
    Q_INVOKABLE void copy();
    Q_INVOKABLE void paste();
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE QString selectedText() const { return hasSelection() ? textBetween(m_selStart, m_selEnd) : QString(); }
    Q_INVOKABLE void clearScrollback();
    Q_INVOKABLE void scrollBy(int lines);
    Q_INVOKABLE void scrollToBottom();
    Q_INVOKABLE void sendText(const QString &text);
    Q_INVOKABLE void terminate();
    /** Find text in the scrollback and on the screen: marks every match and
     *  scrolls to the next one after the current (or before it, backward). */
    Q_INVOKABLE void find(const QString &text, bool backward, bool matchCase);
    Q_INVOKABLE void clearFind();
    /** Where the matches are, as fractions of all the lines (for marks beside the scroll bar). */
    Q_INVOKABLE QVariantList matchFractions() const;

  signals:
    void lookChanged();
    void titleChanged();
    void workingDirectoryChanged();
    void runningChanged();
    void sizeChanged();
    void selectionChanged();
    void scrollChanged();
    void matchesChanged();
    void finished(int exitCode);
    void bell();

  protected:
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;
    void itemChange(ItemChange change, const ItemChangeData &data) override;
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;   // the background, if filled
    bool event(QEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    void inputMethodEvent(QInputMethodEvent *e) override;
    QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    void focusInEvent(QFocusEvent *e) override;
    void focusOutEvent(QFocusEvent *e) override;

  private:
    struct Line
    {
        QList<VTermScreenCell> cells;
    };
    struct Pos   // a cell in the whole buffer: scrollback lines, then the screen
    {
        qint64 line = 0;
        int col = 0;
        bool operator==(const Pos &o) const { return line == o.line && col == o.col; }
        bool operator!=(const Pos &o) const { return !(*this == o); }
        bool operator<(const Pos &o) const { return line < o.line || (line == o.line && col < o.col); }
    };

    // libvterm callbacks
    static int onDamage(VTermRect rect, void *user);
    static int onMoveCursor(VTermPos pos, VTermPos oldpos, int visible, void *user);
    static int onSetTermProp(VTermProp prop, VTermValue *val, void *user);
    static int onBell(void *user);
    static int onPushLine(int cols, const VTermScreenCell *cells, void *user);
    static int onPopLine(int cols, VTermScreenCell *cells, void *user);
    static int onClearScrollback(void *user);
    static int onOsc(int command, VTermStringFragment frag, void *user);
    static void onOutput(const char *s, size_t len, void *user);

    void readPty();
    void writePty(const QByteArray &bytes);
    void flushWrites();
    void childGone();
    void applyColors();
    void updateMetrics();
    void resizeTerminal();
    void scheduleResize();   // the size the layout settles on, a moment later
    void unwrapTopRow();
    void scheduleUpdate();   // repaints the rows marked below, soon
    void resetBlink();

    // What to repaint: everything, one buffer line or lines (those on the screen),
    // the cursor's row, or the rows a change of selection touched
    struct Shown { bool active; Pos a, b; };   // a selection as drawn, a before b
    Shown shownSelection() const;
    void repaintAll();
    void repaintLine(qint64 line);
    void repaintLines(qint64 from, qint64 to);
    void repaintCursor();
    void repaintSelection(const Shown &before);
    void flushRepaint();
    void layoutRows();

    VTermScreenCell cellAt(qint64 line, int col) const;
    qint64 firstScreenLine() const { return m_dropped + m_scrollback.size(); }
    qint64 topVisibleLine() const { return firstScreenLine() - m_scrollOffset; }
    Pos posAt(const QPointF &p) const;
    QString textBetween(Pos a, Pos b) const;
    QString lineText(qint64 line) const;
    void selectWordAt(Pos p);
    bool mouseReporting(Qt::KeyboardModifiers mods) const;
    QColor resolve(VTermColor c, bool isFg) const;
    // 0: no match, 1: a match, 2: the current match, for each column of a line
    QList<char> matchMarks(qint64 line) const;
    // Right to left (Urdu, Pashto, Arabic, Persian, Hebrew): where each column
    // of a line is drawn. Lines without such letters are left alone (rtl false).
    struct Order
    {
        bool rtl = false;
        QList<int> visual;     // logical column → the column it's drawn in
        QList<int> logical;    // drawn column → logical column
        QByteArray level;      // each logical column's bidi level (odd: right to left)
    };
    Order lineOrder(qint64 line, const QList<VTermScreenCell> &cells) const;
    qreal columnX(const Order &order, const QList<VTermScreenCell> &cells, int col) const;
    void paintBidiText(QPainter *p, qint64 line, const QList<VTermScreenCell> &cells, const Order &order, qreal y,
                       const std::function<QColor(int)> &colourAt) const;
    void scrollToLine(qint64 line);

    VTerm *m_vt = nullptr;
    VTermScreen *m_screen = nullptr;
    int m_master = -1;
    pid_t m_child = -1;
    QPointer<QSocketNotifier> m_readNotifier, m_writeNotifier;
    QByteArray m_pending;   // keystrokes the pty couldn't take yet

    QList<Line> m_scrollback;
    qint64 m_dropped = 0;   // scrollback lines dropped off the top (keeps positions stable)
    int m_scrollOffset = 0;
    int m_rows = 24, m_cols = 80;

    QString m_fontFamily = QStringLiteral("monospace");
    int m_fontSize = 14;
    qreal m_lineHeight = 1.15;
    qreal m_cellW = 8, m_cellH = 17, m_ascent = 13;
    QColor m_fg = Qt::white, m_bg = Qt::black, m_cursorColor = Qt::white, m_cursorText = Qt::black;
    QColor m_selColor = QColor(255, 255, 255, 80), m_selText;
    QList<QColor> m_palette;
    QString m_cursorShape = QStringLiteral("block");
    int m_padding = 10;
    bool m_fillBackground = true;
    bool m_monochrome = false;
    bool m_userBlink = true;
    int m_maxScrollback = 10000;
    struct Match { qint64 line; int from, to; };   // columns [from, to)
    QList<Match> m_matches;
    int m_matchIndex = -1;
    QString m_findText;
    QFont m_font, m_fontBold, m_fontItalic, m_fontBoldItalic;
    QFont m_rtlFont, m_rtlFontBold;   // Arabic script: Naskh, fitted to the cells
    bool m_scrollDirty = false;
    qreal m_wheelRest = 0;

    VTermPos m_cursor{0, 0};
    bool m_cursorVisible = true;
    bool m_cursorBlinkWanted = true;
    bool m_blinkOn = true;
    int m_blinkTicks = 0;       // half-blinks since the last typing or output (it stops after 10 s)
    int m_appCursorShape = 0;   // what the program asked for (0 = the theme's)
    int m_mouseMode = VTERM_PROP_MOUSE_NONE;
    bool m_altScreen = false;
    QTimer m_blink, m_repaint, m_resize;
    QList<QQuickPaintedItem *> m_rowItems;   // one per row, top to bottom
    QList<bool> m_dirtyRows;
    bool m_allDirty = true;
    QPointF m_rowsOrigin;    // where the view was in the window, and the pixel ratio,
    qreal m_rowsDpr = 0;     // when the rows were placed on whole pixels

    bool m_selActive = false, m_selecting = false;
    Pos m_selStart, m_selEnd, m_selAnchor;
    int m_clickCount = 0;
    QElapsedTimer m_lastClick;
    int m_mouseButtonDown = 0;

    QString m_title, m_cwd;
    QByteArray m_titleBuf, m_oscBuf;
    QString m_preedit;
};
