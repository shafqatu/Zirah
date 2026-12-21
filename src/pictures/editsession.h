#pragma once
// The Edit panel's state (canvas board PicturesEdit): the picture being edited,
// its Recipe (editengine.h) and a live preview drawn on a worker thread as you
// drag (the newest request wins), undo and redo, the mark-up drawing
// (Zirah.Draw), saving (a copy, or replacing the picture with the original
// kept so Revert works later) and converting many at once.
//
// The preview depends on the tab: Retouch shows the picture without its crop
// and turn (spots are placed on the original's pixels), Crop shows it turned and
// straightened but not cut, the others show everything.
#include <QFutureWatcher>
#include <QImage>
#include <QObject>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QSize>
#include <QTimer>
#include <QVariantMap>
#include <atomic>

#include "editengine.h"
#include "imagesave.h"

class DrawDocument;

namespace Pictures
{
class EditSession : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(bool active READ active NOTIFY activeChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY stateChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)
    Q_PROPERTY(QString path READ path NOTIFY activeChanged)
    Q_PROPERTY(QString tool READ tool WRITE setTool NOTIFY toolChanged)
    Q_PROPERTY(QImage preview READ preview NOTIFY previewChanged)
    Q_PROPERTY(QImage before READ before NOTIFY previewChanged)          // the same view without light, colour and retouch
    Q_PROPERTY(QVariantMap recipe READ recipe NOTIFY recipeChanged)
    Q_PROPERTY(bool modified READ modified NOTIFY recipeChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY recipeChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY recipeChanged)
    Q_PROPERTY(QVariantList histogram READ histogram NOTIFY previewChanged)
    Q_PROPERTY(QSize originalSize READ originalSize NOTIFY activeChanged)
    Q_PROPERTY(QSize resultSize READ resultSize NOTIFY recipeChanged)
    Q_PROPERTY(QSize croppedSize READ croppedSize NOTIFY recipeChanged)
    Q_PROPERTY(int lookRev READ lookRev NOTIFY lookRevChanged)
    Q_PROPERTY(bool canReplace READ canReplace NOTIFY activeChanged)
    Q_PROPERTY(QString replaceKind READ replaceKind NOTIFY activeChanged)
    Q_PROPERTY(bool hasBackup READ hasBackup NOTIFY backupChanged)
    Q_PROPERTY(QObject *markup READ markup CONSTANT)
    Q_PROPERTY(bool markupReady READ markupReady NOTIFY markupReadyChanged)
    Q_PROPERTY(QVariantMap estimate READ estimate NOTIFY estimateChanged)       // {bytes, text, rev}
    Q_PROPERTY(QVariantList kinds READ kinds CONSTANT)                          // [{id, name, lossy, available}]
    Q_PROPERTY(QVariantMap batch READ batch NOTIFY batchChanged)                // {running, done, total, text, …}

  public:
    explicit EditSession(QObject *parent = nullptr);
    ~EditSession() override;
    static EditSession *current();          // for the image provider

    bool active() const { return m_active; }
    bool loading() const { return m_loading; }
    bool busy() const { return m_busy; }
    QString error() const { return m_error; }
    QString path() const { return m_path; }
    QString tool() const { return m_tool; }
    void setTool(const QString &t);
    QImage preview() const { return m_preview; }
    QImage before() const { return m_before; }
    QVariantMap recipe() const { return m_recipe.toMap(); }
    bool modified() const;
    bool canUndo() const { return !m_undo.isEmpty(); }
    bool canRedo() const { return !m_redo.isEmpty(); }
    QVariantList histogram() const { return m_hist; }
    QSize originalSize() const { return m_original.size(); }
    QSize resultSize() const;
    QSize croppedSize() const;
    int lookRev() const { return m_lookRev; }
    bool canReplace() const;
    QString replaceKind() const;
    bool hasBackup() const;
    QObject *markup() const;
    bool markupReady() const { return m_markupReady; }
    QVariantMap estimate() const { return m_estimate; }
    QVariantList kinds() const;
    QVariantMap batch() const { return m_batch; }
    QImage peek(bool encoded) const { return encoded ? m_peekEncoded : m_peekOriginal; }

    // ---- the session ----
    Q_INVOKABLE void start(const QString &path);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void done();                              // keep the changes: replace (original kept) or a copy
    Q_INVOKABLE QString revertToOriginal(const QString &path = QString());
    // A demo recipe for --screenshot (no file written)
    void startWith(const QImage &picture, const QString &path, const QVariantMap &recipe);

    // ---- changes ----
    Q_INVOKABLE void set(const QString &key, const QVariant &value);
    Q_INVOKABLE void setMany(const QVariantMap &values);
    Q_INVOKABLE void reset(const QString &key);
    Q_INVOKABLE void resetAll();
    Q_INVOKABLE void autoEnhance(int amount = 100);
    Q_INVOKABLE void pickGrey(qreal fx, qreal fy);       // fractions of the preview shown
    Q_INVOKABLE void levelHorizon();
    Q_INVOKABLE void setLook(const QString &id);
    Q_INVOKABLE void turn(int quarterTurns);
    Q_INVOKABLE void flip(bool horizontal);
    Q_INVOKABLE void setCrop(qreal x, qreal y, qreal w, qreal h);   // fractions of the turned, straightened picture
    Q_INVOKABLE void setAspect(const QString &aspect);   // free original square 4:5 3:2 16:9 9:16
    Q_INVOKABLE void addSpot(const QVariantMap &spot);   // kind at from radius softness path (fractions of the original)
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    Q_INVOKABLE void commit();                            // a drag ended: the next change is a new undo step
    Q_INVOKABLE void setResizeLongest(int px);            // 0 = keep
    Q_INVOKABLE void setResize(int w, int h);

    // ---- saving ----
    Q_INVOKABLE void updateEstimate(const QVariantMap &options);
    Q_INVOKABLE void saveCopy(const QVariantMap &options);        // name, kind, quality, keepDetails, keepLocation, sRGB
    Q_INVOKABLE void replaceOriginal(const QVariantMap &options);
    Q_INVOKABLE QString copyName(const QString &kind) const;      // "Lake at dawn (edited)"

    // ---- many at once ----
    Q_INVOKABLE void startBatch(const QStringList &paths, const QVariantMap &options);
    Q_INVOKABLE void stopBatch();

  signals:
    void activeChanged();
    void stateChanged();
    void toolChanged();
    void previewChanged();
    void recipeChanged();
    void lookRevChanged();
    void backupChanged();
    void markupReadyChanged();
    void estimateChanged();
    void batchChanged();
    void saved(const QString &path);
    void finished();                                       // the session ended (Done or Cancel)
    void message(const QString &title, const QString &text);

  private:
    void loadOriginal(const QString &path);
    void changeRecipe(const Recipe &r, const QString &mergeKey);
    void schedulePreview();
    void renderPreview();
    Recipe recipeForTool() const;
    void prepareMarkup();
    void finishSave(const QString &target, const SaveOptions &o, bool replacing);
    QString backupPathFor(const QString &path, QString *infoPath = nullptr) const;
    static void pruneBackups();

    bool m_active = false, m_loading = false, m_busy = false;
    QString m_error, m_path, m_tool = "Adjust";
    QImage m_original;       // full size, upright
    QImage m_base;           // the original made small for the preview (longest side kPreviewSide)
    QImage m_preview;
    QImage m_before;
    QVariantList m_hist;
    Recipe m_recipe;
    QList<Recipe> m_undo, m_redo;
    QString m_mergeKey;
    qint64 m_mergeAt = 0;
    int m_lookRev = 0;
    QTimer m_previewTimer;
    quint64 m_previewTicket = 0;
    bool m_previewRunning = false, m_previewAgain = false;
    quint64 m_loadTicket = 0;
    DrawDocument *m_doc = nullptr;
    bool m_markupReady = false;
    QString m_markupRecipe;  // the recipe the mark-up's background was drawn with
    QVariantMap m_estimate;
    quint64 m_estimateTicket = 0;
    QImage m_peekOriginal, m_peekEncoded;
    QVariantMap m_batch;
    std::atomic_bool m_batchStop{false};
};

// image://edit/peek-original/<rev> and image://edit/peek-saved/<rev>: Export's 100% peek
class EditProvider : public QQuickImageProvider
{
  public:
    EditProvider();
    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;
};
}
