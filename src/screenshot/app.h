#pragma once
// The screenshot app's core (QML singleton "ScreenshotApp"): the capture
// session behind the per-screen overlays and the capture bar, taking the
// picture, saving and copying it, the thumbnail, pinned pictures, and handing
// over to the editor and the recorder.
//
// A session: the screens are read first ("frozen"), then every screen's
// overlay shows its frozen picture with the bar on the focused screen. Area,
// Text and Scrolling select a rectangle; Window picks one of Wayfire's
// windows; Screen a whole screen; Colour reads pixels; Record hands the
// choice to the Recorder. With a timer the overlay steps aside and the
// picture is read live when it runs out.
#include "settings.h"

#include <QElapsedTimer>
#include <QHash>
#include <QImage>
#include <QObject>
#include <QPointer>
#include <QRect>
#include <QSet>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>
#include <functional>
#include <memory>

class Clipper;
class Grabber;
class QQmlEngine;
class QJSEngine;
class QThread;
class ScrollWorker;
class WayfireIpc;

class ScreenshotApp : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(ScreenshotApp)
    QML_SINGLETON
    // The session
    Q_PROPERTY(bool active READ active NOTIFY sessionChanged)
    // starting (reading the screens), pick, countdown, scrolling, finishing (joining), flash; "" when off
    Q_PROPERTY(QString phase READ phase NOTIFY sessionChanged)
    Q_PROPERTY(QString mode READ mode NOTIFY sessionChanged)              // area window screen scrolling text colour record
    Q_PROPERTY(QString recordWhat READ recordWhat NOTIFY sessionChanged)  // area window screen
    Q_PROPERTY(QString purpose READ purpose NOTIFY sessionChanged)        // "" or pickArea, pickColour (the portal)
    Q_PROPERTY(QStringList modes READ modes NOTIFY sessionChanged)        // the bar's tiles; "|" between groups
    Q_PROPERTY(bool showBar READ showBar NOTIFY sessionChanged)
    Q_PROPERTY(bool copyOnly READ copyOnly NOTIFY sessionChanged)
    Q_PROPERTY(QString barOutput READ barOutput NOTIFY sessionChanged)
    Q_PROPERTY(int generation READ generation NOTIFY sessionChanged)      // frozen pictures: bump = reload
    Q_PROPERTY(QRect selection READ selection NOTIFY selectionChanged)    // global logical; empty = none
    Q_PROPERTY(QString selectionOutput READ selectionOutput NOTIFY selectionChanged)
    Q_PROPERTY(QVariantList views READ views NOTIFY viewsChanged)         // [{id, name, title, x, y, w, h, output}], top first
    Q_PROPERTY(int hoverView READ hoverView WRITE setHoverView NOTIFY hoverChanged)
    Q_PROPERTY(QString hoverOutput READ hoverOutput WRITE setHoverOutput NOTIFY hoverChanged)
    Q_PROPERTY(QString aimOutput READ aimOutput NOTIFY aimChanged)        // Colour: where the magnifier is,
    Q_PROPERTY(QPoint aim READ aim NOTIFY aimChanged)                     // in that screen's picture pixels
    Q_PROPERTY(int countdown READ countdown NOTIFY countdownChanged)
    Q_PROPERTY(QVariantMap picked READ picked NOTIFY pickedChanged)       // the colour card: {hex, rgb, hsl}
    Q_PROPERTY(QVariantMap scroll READ scroll NOTIFY scrollChanged)       // {screens, width, height, state, auto, gen}
    Q_PROPERTY(QString message READ message NOTIFY messageChanged)        // a short word on the hint pill
    // After the shot
    Q_PROPERTY(QVariantMap thumb READ thumb NOTIFY thumbChanged)
    // A program other than the shell wants a picture at once: the card asking
    // the person. {what: window|screen, copyOnly, name, icon, appId, program, pid,
    // output: the screen it shows on}; {} = none
    Q_PROPERTY(QVariantMap asking READ asking NOTIFY askingChanged)
    Q_PROPERTY(QVariantList pins READ pins NOTIFY pinsChanged)
    Q_PROPERTY(QObject *settings READ settings CONSTANT)
    Q_PROPERTY(bool editorAvailable READ editorAvailable CONSTANT)
    Q_PROPERTY(bool recorderAvailable READ recorderAvailable CONSTANT)  // the recorder's part is in this build
    Q_PROPERTY(bool whiteboardAvailable READ whiteboardAvailable NOTIFY whiteboardChanged)  // /usr/bin/ferrix-whiteboard, checked at start

  public:
    explicit ScreenshotApp(ShotSettings *settings, QObject *parent = nullptr);
    ~ScreenshotApp() override;
    static ScreenshotApp *instance();
    static ScreenshotApp *create(QQmlEngine *, QJSEngine *);
    void setEngine(QQmlEngine *engine) { m_engine = engine; }

    // Requests (D-Bus and the command line)
    /** The capture bar; mode "" = the kind of picture taken last. */
    void bar(const QString &mode = QString(), bool copyOnly = false);
    void windowNow(bool copyOnly);
    void screenNow(bool copyOnly);
    /** windowNow or screenNow (what: "window" or "screen") once the person says yes on the card; who: callers::describe(). */
    void askFirst(const QString &what, bool copyOnly, const QVariantMap &who);
    void stopRecording();
    using AreaReply = std::function<void(bool ok, const QString &path)>;
    using ColourReply = std::function<void(bool ok, double r, double g, double b)>;
    void pickArea(AreaReply reply);
    void pickColour(ColourReply reply);
    /** Anything still going on that should keep the app running. */
    bool busy() const;
    // For selftest.cpp (development): windows without Wayfire, a thumbnail from a file
    void setViewsForTest(const QVariantList &views) { m_views = views; emit viewsChanged(); }
    void showThumbForTest(const QString &path);
    void setWhiteboardForTest(bool on) { m_whiteboard = on; emit whiteboardChanged(); }

    bool active() const { return !m_phase.isEmpty(); }
    QString phase() const { return m_phase; }
    QString mode() const { return m_mode; }
    QString recordWhat() const { return m_recordWhat; }
    QString purpose() const { return m_purpose; }
    QStringList modes() const;
    bool showBar() const { return m_showBar; }
    bool copyOnly() const { return m_copyOnly; }
    QString barOutput() const { return m_barOutput; }
    int generation() const { return m_generation; }
    QRect selection() const { return m_selection; }
    QString selectionOutput() const { return m_selectionOutput; }
    QVariantList views() const { return m_views; }
    int hoverView() const { return m_hoverView; }
    void setHoverView(int id);
    QString hoverOutput() const { return m_hoverOutput; }
    void setHoverOutput(const QString &o);
    int countdown() const { return m_countdown; }
    QString aimOutput() const { return m_aimOutput; }
    QPoint aim() const { return m_aim; }
    QVariantMap picked() const { return m_picked; }
    QVariantMap scroll() const { return m_scroll; }
    QString message() const { return m_message; }
    QVariantMap thumb() const { return m_thumb; }
    QVariantMap asking() const { return m_asking; }
    QVariantList pins() const { return m_pins; }
    QObject *settings() const;
    bool editorAvailable() const;
    bool recorderAvailable() const;
    bool whiteboardAvailable() const { return m_whiteboard; }

    // The session, from QML
    Q_INVOKABLE void setMode(const QString &mode);
    Q_INVOKABLE void setRecordWhat(const QString &what);
    Q_INVOKABLE void setSelection(const QRectF &globalLogical, const QString &output);
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE void nudgeSelection(int dx, int dy, bool resize);   // arrow keys (Shift: resize)
    Q_INVOKABLE void nextView(int step);                            // Tab, Shift+Tab
    Q_INVOKABLE void setAim(const QString &output, const QPointF &pixel);
    Q_INVOKABLE void moveAim(int dx, int dy);                       // arrow keys in Colour
    Q_INVOKABLE void pickAtAim();                                   // Enter in Colour
    Q_INVOKABLE void take(bool ctrl = false);               // Enter, or the bar's main button
    Q_INVOKABLE void takeWindow(int viewId, bool ctrl = false);
    Q_INVOKABLE void takeScreen(const QString &output, bool ctrl = false);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void pickColourAt(const QString &output, const QPointF &pixel);
    Q_INVOKABLE void showColour(const QString &hex);         // a recent swatch: copy it again
    Q_INVOKABLE void startScrolling();
    Q_INVOKABLE void scrollStep();                            // Space: one push down
    Q_INVOKABLE void setAutoScroll(bool on);                  // Scroll for me
    Q_INVOKABLE void finishScrolling();
    Q_INVOKABLE QVariantMap outputInfo(const QString &output) const;   // {x, y, width, height, scale}
    Q_INVOKABLE void flashMessage(const QString &text);

    // The card: the person's answer
    Q_INVOKABLE void answerAsking(bool allow);

    // The thumbnail and pins
    Q_INVOKABLE void thumbAction(const QString &action);     // edit text pin show save close hold release dropped
    Q_INVOKABLE void closePin(int id);

    // For the editor and the recorder (and the thumbnail)
    Q_INVOKABLE void pin(const QString &path);
    Q_INVOKABLE void showInFiles(const QString &path);
    Q_INVOKABLE void sendByMail(const QString &path);
    Q_INVOKABLE void sendToWhiteboard(const QString &path);
    Q_INVOKABLE void edit(const QString &path, const QString &mode = QStringLiteral("markup"));
    Q_INVOKABLE bool copyImage(const QString &path);
    Q_INVOKABLE void copyText(const QString &text);
    Q_INVOKABLE void notify(const QString &summary, const QString &body = QString());
    Q_INVOKABLE void paintWhole(QObject *window);
    // Hides the pointer while an overlay draws its own crosshair, and brings it
    // back when no overlay asks any more (one call per overlay and change).
    // Qt::BlankCursor isn't enough: Qt 6.8 on Wayfire shows the arrow for it,
    // and a cursor set on an item doesn't reach the compositor either, so an
    // app-wide transparent picture stands in for "no pointer".
    Q_INVOKABLE void setPointerHidden(QObject *item, bool hidden);

  signals:
    void sessionChanged();
    void selectionChanged();
    void viewsChanged();
    void hoverChanged();
    void countdownChanged();
    void aimChanged();
    void whiteboardChanged();
    void pickedChanged();
    void scrollChanged();
    void messageChanged();
    void thumbChanged();
    void askingChanged();
    void pinsChanged();

  private slots:
    void onNotificationAction(uint id, const QString &key);
    void onNotificationClosed(uint id, uint reason);
    void onRecordingFinished(const QString &path);
    void onOcrDone(const QVariantList &lines);

  private:
    struct Frozen {
        QImage image, withCursor;   // withCursor only when the pointer setting is on
        qreal scale = 1;
        QRect geometry;             // global logical
    };
    enum class Live { Region, Output, View };

    bool begin(const QString &mode, const QString &purpose, bool copyOnly, bool showBar);
    bool freeze();
    void end();
    void setPhase(const QString &phase);
    void refreshViews();
    void focusedOutput(std::function<void(const QString &)> then);
    QImage crop(const QString &output, const QRect &globalLogical) const;
    void countdownThen(std::function<void()> shot);
    void flashThen(const QString &output, std::function<void()> then);
    void liveShot(Live kind, const QRect &rect, const QString &output, quint32 view, bool copyOnly);
    void deliver(const QImage &image, bool copyOnly, const QString &output);
    void readText(const QImage &image);
    void startRecording(const QVariantMap &what);
    QObject *recorder();
    QObject *makeFromModule(const QString &type, const QVariantMap &props);
    void showThumb(const QImage &image, const QString &path, bool saved, bool copied);
    void hideThumb();
    void pinImage(const QImage &image, const QString &path);
    uint sendNotification(const QString &summary, const QString &body, const QStringList &actions = {}, int urgency = 1);
    void fail(const QString &why);
    void shutter();
    int grabFlags(bool window) const;
    QString nameFor(const QString &appId, const QString &title) const;

    ShotSettings *m_settings;
    QQmlEngine *m_engine = nullptr;
    std::unique_ptr<Grabber> m_grabber;
    Clipper *m_clipper = nullptr;
    WayfireIpc *m_ipc;

    QString m_phase, m_mode = QStringLiteral("area"), m_recordWhat = QStringLiteral("area"), m_purpose;
    QString m_barMode = QStringLiteral("area");
    bool m_showBar = true, m_copyOnly = false;
    QString m_barOutput;
    int m_generation = 0;
    QHash<QString, Frozen> m_frozen;
    QRect m_selection, m_lastSelection;
    QString m_selectionOutput, m_lastSelectionOutput;
    QVariantList m_views;
    int m_hoverView = -1;
    QString m_hoverOutput;
    QString m_lastOutput;          // where the last picture was taken (pins open there)
    QString m_aimOutput;
    QPoint m_aim;
    QString m_message;
    QTimer m_messageTimer;

    // Timer
    int m_countdown = 0;
    QTimer m_countdownTimer;
    std::function<void()> m_afterCountdown;

    // Colour
    QVariantMap m_picked;

    // Scrolling
    QThread *m_scrollThread = nullptr;
    ScrollWorker *m_scrollWorker = nullptr;
    QVariantMap m_scroll;
    QSet<QObject *> m_pointerHiders;   // overlays that want the pointer hidden
    QTimer m_autoScroll;
    int m_sameInARow = 0;
    // Scroll for me pushes once, then waits until that push has been joined
    // (or nothing moved) before the next, with as many wheel steps as move
    // the content about half the area, measured from what the last push did
    int m_autoSteps = 2;
    bool m_autoWaiting = false;
    int m_autoPushedHeight = 0;
    QElapsedTimer m_autoPushTime;
    int m_scrollGen = 0;

    // The portal's questions
    AreaReply m_areaReply;
    ColourReply m_colourReply;

    // After the shot
    QVariantMap m_thumb;
    QVariantMap m_asking;
    QImage m_thumbImage;
    QTimer m_thumbTimer;
    int m_thumbGen = 0;
    int m_saving = 0;
    QVariantList m_pins;
    int m_pinSeq = 0;
    QHash<uint, QVariantMap> m_notes;   // notification id → {kind, path}
    QPointer<QObject> m_ocr;
    int m_ocrJobs = 0;
    QPointer<QObject> m_recorder;
    bool m_recorderLooked = false;
    mutable int m_editorKnown = -1;
    bool m_whiteboard = false;
};
