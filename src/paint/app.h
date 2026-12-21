#pragma once
// Paint as a whole, for QML: the open picture (Document), the tools'
// settings (~/.config/zirah/paint.json), the two colours and the recent
// ones, layers, selections, adjustments and filters, opening and saving
// (Pictures), the clipboard, and the D-Bus service org.zirah.Paint.
#include "brush.h"
#include "canvas.h"
#include "document.h"
#include "pixels.h"

#include <QDBusContext>
#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantMap>

namespace Paint
{
class PaintApp : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(PaintApp)
    QML_SINGLETON
    Q_PROPERTY(QVariantMap settings READ settings NOTIFY settingsChanged)
    Q_PROPERTY(QString title READ title NOTIFY fileChanged)               // "Evening lake.ora", "Untitled"
    Q_PROPERTY(QString path READ path NOTIFY fileChanged)
    Q_PROPERTY(QString baseName READ baseName NOTIFY fileChanged)         // "Evening lake"
    Q_PROPERTY(bool modified READ modified NOTIFY fileChanged)
    Q_PROPERTY(int pictureWidth READ pictureWidth NOTIFY sizeChanged)
    Q_PROPERTY(int pictureHeight READ pictureHeight NOTIFY sizeChanged)
    Q_PROPERTY(QVariantList layers READ layers NOTIFY layersChanged)      // top first
    Q_PROPERTY(int currentLayer READ currentLayer NOTIFY layersChanged)   // index in the document (bottom first)
    Q_PROPERTY(QString currentLayerName READ currentLayerName NOTIFY layersChanged)
    Q_PROPERTY(int thumbRev READ thumbRev NOTIFY thumbRevChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY historyChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY historyChanged)
    Q_PROPERTY(QString undoLabel READ undoLabel NOTIFY historyChanged)
    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY selectionChanged)
    Q_PROPERTY(QRect selectionBounds READ selectionBounds NOTIFY selectionChanged)
    Q_PROPERTY(QVariantList recentColours READ recentColours NOTIFY settingsChanged)
    Q_PROPERTY(QColor colour READ colour NOTIFY settingsChanged)
    Q_PROPERTY(QColor colour2 READ colour2 NOTIFY settingsChanged)
    Q_PROPERTY(QVariantMap adjust READ adjust NOTIFY adjustChanged)
    Q_PROPERTY(bool adjustPending READ adjustPending NOTIFY adjustChanged)
    Q_PROPERTY(QVariantList histogram READ histogram NOTIFY histogramChanged)
    Q_PROPERTY(bool filterPending READ filterPending NOTIFY filterChanged)
    Q_PROPERTY(int filterRev READ filterRev NOTIFY filterRevChanged)
    Q_PROPERTY(QSize clipboardSize READ clipboardSize NOTIFY clipboardChanged)
    Q_PROPERTY(QString picturesFolder READ picturesFolder CONSTANT)
    Q_PROPERTY(QVariantList brushes READ brushes CONSTANT)
    Q_PROPERTY(QVariantMap demo READ demo CONSTANT)                       // --screenshot: theme, dark, step
    Q_PROPERTY(bool canWriteWebp READ canWriteWebp CONSTANT)

  public:
    static PaintApp *instance();
    static PaintApp *create(QQmlEngine *, QJSEngine *);

    Document *document() const { return m_doc; }
    QVariantMap settings() const { return m_settings; }
    QString title() const;
    QString path() const { return m_doc->path(); }
    QString baseName() const;
    bool modified() const { return m_doc->modified(); }
    int pictureWidth() const { return m_doc->size().width(); }
    int pictureHeight() const { return m_doc->size().height(); }
    QVariantList layers() const;
    int currentLayer() const { return m_doc->currentIndex(); }
    QString currentLayerName() const;
    int thumbRev() const { return m_thumbRev; }
    bool canUndo() const { return m_doc->canUndo(); }
    bool canRedo() const { return m_doc->canRedo(); }
    QString undoLabel() const { return m_doc->undoLabel(); }
    bool hasSelection() const { return m_doc->hasSelection(); }
    QRect selectionBounds() const { return m_doc->selectionHardBounds(); }
    QVariantList recentColours() const;
    QColor colour() const;
    QColor colour2() const;
    QVariantMap adjust() const { return m_adjust; }
    bool adjustPending() const;
    QVariantList histogram() const { return m_histogram; }
    bool filterPending() const { return m_filterPending; }
    int filterRev() const { return m_filterRev; }
    QSize clipboardSize() const { return m_clipboardSize; }
    QString picturesFolder() const;
    QVariantList brushes() const;
    QVariantMap demo() const { return m_demo; }
    bool canWriteWebp() const;

    // Start-up: a picture from the command line, or a new one
    void start(const QStringList &paths);
    // --screenshot: the demo picture set up as a step of the design shows it
    void setDemo(const QVariantMap &demo) { m_demo = demo; }
    Q_INVOKABLE void setUpDemo(const QString &step);
    Q_INVOKABLE QVariantList demoStroke() const;     // the tidy shapes board's rough circle
    static void setPersist(bool on);                 // tests and screenshots leave the settings file alone

    // Settings and tools
    Q_INVOKABLE void set(const QString &key, const QVariant &value);
    BrushSettings brushFor(const QString &tool) const;
    Q_INVOKABLE QString presetNameFor(const QString &tool) const;
    Q_INVOKABLE int toolValue(const QString &tool, const QString &what) const;   // size, opacity, softness
    Q_INVOKABLE void setToolValue(const QString &tool, const QString &what, int value);
    Q_INVOKABLE void setPreset(const QString &tool, const QString &presetId);

    // Colours
    Q_INVOKABLE void setColour(const QColor &c);
    Q_INVOKABLE void setColour2(const QColor &c);
    Q_INVOKABLE void swapColours();
    Q_INVOKABLE void useColour(const QColor &c);     // painted with: to the recent colours
    Q_INVOKABLE QColor parseColour(const QString &text) const;   // "#FBCFE8", "fbcfe8", "pink"; invalid when not one

    // Files
    Q_INVOKABLE void newPicture(int width, int height, const QString &background);   // white, clear, colour
    Q_INVOKABLE bool openPath(const QString &path);
    Q_INVOKABLE bool addAsLayers(const QStringList &paths);
    Q_INVOKABLE QVariantMap saveInfo(const QString &name, const QString &kind) const;   // {path, exists, joins, same}
    Q_INVOKABLE QVariantMap save(const QString &name, const QString &kind);             // {ok, error, path}
    Q_INVOKABLE bool saveAgain();                    // Ctrl+S on a picture that has a file
    Q_INVOKABLE QVariantList places() const;
    Q_INVOKABLE QVariantList listFolder(const QString &folder) const;
    Q_INVOKABLE QString folderOf(const QString &path) const;
    Q_INVOKABLE QString fileName(const QString &path) const;
    Q_INVOKABLE QString localPath(const QString &urlOrPath) const;
    Q_INVOKABLE bool isPicture(const QString &path) const;

    // History
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();

    // Layers (index: the document's, bottom first)
    Q_INVOKABLE void selectLayer(int index);
    Q_INVOKABLE void addLayer();
    Q_INVOKABLE void copyLayer();
    Q_INVOKABLE void joinDown();
    Q_INVOKABLE void deleteLayer();
    Q_INVOKABLE void moveLayer(int from, int to);
    Q_INVOKABLE void setLayerVisible(int index, bool on);
    Q_INVOKABLE void setLayerLocked(int index, bool on);
    Q_INVOKABLE void setLayerOpacity(int index, qreal opacity, bool done);
    Q_INVOKABLE void setLayerBlend(int index, const QString &blend);
    Q_INVOKABLE void renameLayer(int index, const QString &name);
    Q_INVOKABLE QVariantList blendModes() const;     // [{id, name, note}]

    // Selection
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void deselect();
    Q_INVOKABLE void invertSelection();
    Q_INVOKABLE void copy();
    Q_INVOKABLE void cut();
    Q_INVOKABLE void paste(const QPoint &visibleCentre);
    Q_INVOKABLE void fillSelection();
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE QString selectionNote() const;
    Q_INVOKABLE bool drawText(qreal x, qreal y, const QString &text, const QString &family);

    // Adjust (values: brightness, contrast, hue, saturation, black, white, gamma)
    Q_INVOKABLE void setAdjust(const QString &key, qreal value);
    Q_INVOKABLE void resetAdjust();
    Q_INVOKABLE void keepAdjust();
    Q_INVOKABLE void startAdjust();                 // the Adjust tool is chosen
    Q_INVOKABLE void endAdjust();                   // and left: what isn't kept goes

    // Filters
    Q_INVOKABLE void setFilter(const QString &kind);
    Q_INVOKABLE void setFilterStrength(int value);
    Q_INVOKABLE void startFilters();
    Q_INVOKABLE void applyFilter();
    Q_INVOKABLE void cancelFilter();
    Q_INVOKABLE QString filterNote() const;

    void setCanvas(Canvas *c) { m_canvas = c; }

  signals:
    void settingsChanged();
    void fileChanged();
    void sizeChanged();
    void layersChanged();
    void thumbRevChanged();
    void historyChanged();
    void selectionChanged();
    void adjustChanged();
    void histogramChanged();
    void filterChanged();
    void filterRevChanged();
    void clipboardChanged();
    void toast(const QString &title, const QString &text);
    void openRequested(const QStringList &paths);    // from D-Bus or a second start
    void raiseRequested();

  private:
    explicit PaintApp(QObject *parent = nullptr);
    void loadSettings();
    void writeSettings();
    void scheduleWrite();
    void updatePreview();
    void updateHistogram();
    QVariantMap pictureExtra() const;
    void takeExtra(const QVariantMap &extra);
    QString savePathFor(const QString &name, const QString &kind) const;

    Document *m_doc = nullptr;
    QPointer<Canvas> m_canvas;
    QVariantMap m_settings;
    QString m_settingsPath;
    QTimer m_writeTimer, m_previewTimer;
    int m_thumbRev = 1;
    QVariantMap m_adjust;
    bool m_adjusting = false;
    QVariantList m_histogram;
    bool m_filtering = false, m_filterPending = false;
    int m_filterRev = 1;
    QSize m_clipboardSize;
    QVariantMap m_demo;
};

// org.zirah.Paint on the session bus
class Service : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Paint")

  public:
    explicit Service(PaintApp *app);
    bool registerOnBus();

  public slots:
    Q_SCRIPTABLE bool Open(const QStringList &paths);
    Q_SCRIPTABLE void Activate();

  private:
    PaintApp *m_app;
};
}
