#pragma once
// A drawing: marks over an optional picture, with undo and redo, JSON and
// saving as a picture. The screenshot editor puts a screenshot underneath;
// a whiteboard has no picture, just a page (or no edges at all).
#include "mark.h"
#include "renderer.h"

#include <QImage>
#include <QObject>
#include <QSizeF>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>
#include <optional>

class DrawDocument : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    // The picture underneath: a file path or file: URL ("" = none)
    Q_PROPERTY(QString source READ source WRITE setSource NOTIFY backgroundChanged)
    Q_PROPERTY(bool hasBackground READ hasBackground NOTIFY backgroundChanged)
    // Without a picture: the page's size (empty = an endless board) and colour
    Q_PROPERTY(QSizeF pageSize READ pageSize WRITE setPageSize NOTIFY pageChanged)
    Q_PROPERTY(QColor pageColor READ pageColor WRITE setPageColor NOTIFY pageChanged)
    // The picture's or page's size in document pixels (empty when endless)
    Q_PROPERTY(QSizeF size READ size NOTIFY sizeChanged)
    // Document pixels per screen pixel of the shot (2 for a shot of a 2× screen):
    // pen sizes and text are scaled by it so they look the same on any screen
    Q_PROPERTY(qreal unitScale READ unitScale WRITE setUnitScale NOTIFY unitScaleChanged)
    Q_PROPERTY(bool halos READ halos WRITE setHalos NOTIFY halosChanged)
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(bool hasCrop READ hasCrop NOTIFY changed)
    Q_PROPERTY(QRectF exportRect READ exportRect NOTIFY changed)       // what a saved file covers
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY undoChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY undoChanged)
    Q_PROPERTY(bool modified READ modified NOTIFY modifiedChanged)     // since load or markSaved()
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)

  public:
    explicit DrawDocument(QObject *parent = nullptr);

    QString source() const { return m_source; }
    void setSource(const QString &source);
    bool hasBackground() const { return !m_scene.background.isNull(); }
    QSizeF pageSize() const { return m_scene.pageSize; }
    void setPageSize(const QSizeF &size);
    QColor pageColor() const { return m_scene.pageColor; }
    void setPageColor(const QColor &color);
    QSizeF size() const;
    qreal unitScale() const { return m_unitScale; }
    void setUnitScale(qreal scale);
    bool halos() const { return m_scene.halos; }
    void setHalos(bool on);
    int count() const;
    bool hasCrop() const;
    QRectF exportRect() const { return ZirahDraw::Renderer::exportArea(m_scene); }
    bool canUndo() const { return !m_undo.isEmpty(); }
    bool canRedo() const { return !m_redo.isEmpty(); }
    bool modified() const { return m_modified; }
    QString error() const { return m_error; }

    // ---- C++ ----
    const ZirahDraw::Scene &scene() const { return m_scene; }
    const QList<ZirahDraw::Mark> &marks() const { return m_scene.marks; }
    const ZirahDraw::Mark *find(int id) const;
    int indexOf(int id) const;
    // Adds a mark (a fresh id and seed when it has none) and returns its id. Picture
    // effects go under the other marks, so arrows and text stay on top of them;
    // a crop replaces the old one.
    int add(ZirahDraw::Mark mark);
    bool replace(const ZirahDraw::Mark &mark);   // the mark with the same id
    bool remove(int id);
    void setBackground(const QImage &image);
    // Changes between begin and commit are one undo step (they nest); cancel puts
    // everything back as it was at begin.
    void beginChange();
    void commitChange();
    void cancelChange();
    bool changing() const { return m_depth > 0; }

    // ---- QML ----
    Q_INVOKABLE bool load(const QString &pathOrUrl);
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    Q_INVOKABLE QString toJson() const;
    Q_INVOKABLE bool fromJson(const QString &json);         // replaces the marks (one undo step)
    Q_INVOKABLE bool saveJson(const QString &path) const;
    Q_INVOKABLE bool loadJson(const QString &path);
    // The saved file's pixels; saving returns "" or what went wrong
    Q_INVOKABLE QImage renderImage() const;
    Q_INVOKABLE QString saveImage(const QString &path, int quality = -1) const;
    Q_INVOKABLE bool copyImage() const;                      // to the clipboard
    Q_INVOKABLE QImage backgroundImage() const { return m_scene.background; }
    Q_INVOKABLE QVariantList markList() const;
    Q_INVOKABLE QVariantMap mark(int id) const;
    Q_INVOKABLE int addMark(const QVariantMap &mark);
    Q_INVOKABLE bool updateMark(int id, const QVariantMap &changes);
    Q_INVOKABLE bool removeMark(int id);
    Q_INVOKABLE int duplicateMark(int id, qreal dx = 16, qreal dy = 16);
    Q_INVOKABLE void bringToFront(int id);
    Q_INVOKABLE void sendToBack(int id);
    Q_INVOKABLE void clear();
    Q_INVOKABLE void markSaved();
    Q_INVOKABLE int countOf(const QString &kind) const;
    Q_INVOKABLE int nextStepNumber() const;

  signals:
    void changed();
    void backgroundChanged();
    void pageChanged();
    void sizeChanged();
    void unitScaleChanged();
    void halosChanged();
    void undoChanged();
    void modifiedChanged();
    void errorChanged();

  private:
    void setMarks(const QList<ZirahDraw::Mark> &marks);
    void setError(const QString &e);
    void updateModified();
    int freshId() const;

    ZirahDraw::Scene m_scene;
    QString m_source;
    qreal m_unitScale = 1;
    QList<QList<ZirahDraw::Mark>> m_undo, m_redo;
    std::optional<QList<ZirahDraw::Mark>> m_pending;
    int m_depth = 0;
    QList<ZirahDraw::Mark> m_saved;
    bool m_modified = false;
    QString m_error;
};
