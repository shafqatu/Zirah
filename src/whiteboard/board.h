#pragma once
// A whiteboard: its elements bottom to top, the pictures kept inside it,
// undo and redo, and its file. Boards save themselves (to Documents › Boards
// unless opened from elsewhere) a moment after every change, in Zirah's own
// board file: JSON with the pictures inside, so a board opens the same on
// another computer. A PNG exported from a board can carry the board in a
// text chunk; opening that picture opens the board again.
//
// Pages: a board has one page or more, and each window shows one of them. An
// element carries the number of the page it is on; a page itself is an
// element too (Type::Page: its name and its place), so adding, naming,
// moving and deleting pages is undone, saved and shared like any change. A
// board that never had a second page has no Page element: its one page is
// number 0, which is also what elements from before pages carry.
#include "element.h"

#include <QByteArray>
#include <QElapsedTimer>
#include <QHash>
#include <QImage>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>
#include <climits>

namespace Wb
{
class Board : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Boards come from WhiteboardApp")
    Q_PROPERTY(QString name READ name NOTIFY nameChanged)
    Q_PROPERTY(QString path READ path NOTIFY pathChanged)
    Q_PROPERTY(QString saveState READ saveState NOTIFY saveStateChanged)   // new, edited, saving, saved, error
    Q_PROPERTY(QString saveError READ saveError NOTIFY saveStateChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY undoChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY undoChanged)
    Q_PROPERTY(QString undoName READ undoName NOTIFY undoChanged)     // the step undo takes back, when it has a name ("Claude: placed SoC")
    Q_PROPERTY(QString redoName READ redoName NOTIFY undoChanged)
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Q_PROPERTY(QVariantList frames READ frames NOTIFY changed)              // this page's: [{id, name, order, number}]
    Q_PROPERTY(int slideCount READ slideCount NOTIFY changed)               // frames on every page
    Q_PROPERTY(int firstSlide READ firstSlide NOTIFY changed)
    Q_PROPERTY(QVariantList pages READ pages NOTIFY changed)                // [{key, name, number, count}] in order
    Q_PROPERTY(int page READ page WRITE setPage NOTIFY pageChanged)        // the one shown here
    Q_PROPERTY(int pageIndex READ pageIndex NOTIFY changed)
    Q_PROPERTY(int pageCount READ pageCount NOTIFY changed)
    Q_PROPERTY(bool readOnly READ readOnly NOTIFY readOnlyChanged)
    Q_PROPERTY(bool fromPicture READ fromPicture NOTIFY pathChanged)        // opened from a PNG that carried it

  public:
    struct Picture {
        QByteArray data;
        QString mime;
        QSize size;
        mutable QImage image;       // decoded on first use
        mutable QImage screen;      // at most 2048 px on the long side, for the screen
    };

    explicit Board(QObject *parent = nullptr);
    ~Board() override;

    static QString boardsFolder();          // ~/Documents/Boards
    static QString extension() { return QStringLiteral("fxboard"); }
    static QString pngKey() { return QStringLiteral("zirah-board"); }
    // What a board file's "format" says: zirah-board, or ferrix-board from before Ferrix became Zirah
    static bool isBoardFormat(const QString &format);

    QString name() const { return m_name; }
    QString path() const { return m_path; }
    QString saveState() const { return m_saveState; }
    QString saveError() const { return m_saveError; }
    bool fromPicture() const { return m_fromPicture; }
    bool canUndo() const { return !m_undo.isEmpty() && !m_readOnly; }
    int undoDepth() const { return int(m_undo.size()); }      // steps there are to undo
    QString undoName() const { return m_undo.isEmpty() || m_readOnly ? QString() : m_undo.last().label; }
    QString redoName() const { return m_redo.isEmpty() || m_readOnly ? QString() : m_redo.last().label; }
    void nameStep(const QString &label) { m_stepLabel = label; }   // the step being made (before its commit)
    bool canRedo() const { return !m_redo.isEmpty() && !m_readOnly; }
    int count() const { return int(m_elements.size()); }
    int revision() const { return m_revision; }
    QVariantList frames() const;
    int slideCount() const { return int(slides().size()); }
    int firstSlide() const { return slides().value(0); }
    bool isEmpty() const { return m_elements.isEmpty(); }

    // ---- elements ------------------------------------------------------------
    const QList<Element> &elements() const { return m_elements; }
    const Element *find(int id) const;
    int indexOf(int id) const;
    QList<int> ids() const;

    // Changes. Everything between begin() and commit() is one undo step;
    // a change made outside them is a step of its own.
    void begin();
    void commit();
    void cancel();                  // back to how it was at begin()
    bool changing() const { return m_depth > 0; }
    // Joins this step to the last one when that had the same key and was
    // moments ago (typing in the Mermaid editor is one undo step, not one per key)
    void mergeWithLast(const QString &key) { m_mergeKey = key; }

    int add(Element e, int index = -1);        // gives it an id, a seed and a revision; returns the id
    Element *edit(int id);                      // to change it (counts as a change)
    void remove(const QList<int> &ids);
    void setElements(const QList<Element> &list);
    void toFront(const QList<int> &ids);
    void toBack(const QList<int> &ids);
    void forward(const QList<int> &ids);
    void backward(const QList<int> &ids);
    // Lines and arrows follow the shapes they join, each end at its own spot;
    // called by commit() and while dragging. Ends joined to shapes that are
    // gone come loose; lines with wire jumps hop where they cross others.
    void refresh();
    int newGroupId();
    quint32 newSeed();

    // ---- pictures ------------------------------------------------------------
    QString addPicture(const QByteArray &data);     // "" when it isn't a picture
    QString addImage(const QImage &image);
    const Picture *picture(const QString &id) const;
    QImage pictureImage(const QString &id) const;
    QImage screenImage(const QString &id) const;
    QSize pictureSize(const QString &id) const;

    // ---- undo ---------------------------------------------------------------
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    void dropLastUndo();            // forget the step just taken (an empty text that went away)

    // ---- geometry -------------------------------------------------------------
    // Drawn bounds, frames' labels included: of `only`, or else of what is on `page`
    QRectF contentBounds(const QSet<int> &only = {}, int page = kHere) const;
    QList<int> frameContents(int frameId) const;              // what lies inside a frame (on its page)
    QList<int> slides() const;                                 // frames in slide order: page by page
    QList<int> slidesOn(int page = kHere) const;               // one page's frames, in order
    // What Present shows, in order: each page's frames, or the page itself
    // when it has none (and something on it, or is the only one)
    struct Slide {
        int page = 0;
        int frame = 0;      // 0: the whole page
    };
    QList<Slide> presentation() const;
    // Where Present starts: that frame's slide, or the page shown's first
    Q_INVOKABLE int slideFor(int frame) const;
    QList<int> children(int id) const;                         // mind map
    QList<int> descendants(int id) const;
    int mindRoot(int id) const;
    int mindLevel(int id) const;
    void layoutMind(int anyId);                                // both sides of the root, laid out again
    QString labelOf(int id) const;                             // its words, or its kind

    // ---- the file ------------------------------------------------------------
    QByteArray toJson(const QSet<int> &only = {}, bool compact = true) const;
    bool fromJson(const QByteArray &json, QString *error);
    // A part of a board (copy and paste): elements with new ids, placed `offset` away
    // On the page shown; `sameLook`: the sketchy lines drawn as they were (a copied page)
    QList<int> paste(const QByteArray &json, QPointF offset, QPointF *centreOut = nullptr, bool sameLook = false);
    bool open(const QString &path, QString *error);
    Q_INVOKABLE bool save();
    Q_INVOKABLE bool rename(const QString &name);
    void startNew(const QString &name = QString());
    void setView(const QVariantMap &view) { m_view = view; }
    QVariantMap view() const { return m_view; }
    bool hasUnsavedChanges() const { return m_dirty; }
    // Only the open board saves itself (previews and tests don't)
    void setAutoSave(bool on) { m_autoSave = on; }
    // The board inside a PNG's text chunk (exported with "Keep the board inside")
    static QByteArray boardInPng(const QString &path);
    static QString uniquePath(const QString &folder, const QString &name, const QString &ext);

    // ---- sharing (share.h) -------------------------------------------------------
    // While shared, every step (commit, undo, redo) is told by stepped(): the
    // elements it added or changed, whole ("set"), the ids it took away
    // ("remove"), the order when that changed ("order"), the pictures the
    // others don't have yet ("pictures") and, for the sender alone, the stamps
    // it gave ("stamps"). Someone else's step comes in by applyChange(), and
    // isn't in this board's undo; `keep` gives one's own step, back from the
    // host, the stamps it had, so it can still be undone.
    void setShared(bool on);
    bool shared() const { return m_shared; }
    void applyChange(const QJsonObject &change, const QHash<int, quint64> &keep = {});
    // Where this person's new ids start (the host gives each their own block);
    // `afterAll`: just past every id on the board, as when sharing is over
    void setNextIds(int id, int group);
    void setNextIdsAfterAll();
    int nextId() const { return m_nextId; }
    int nextGroup() const { return m_nextGroup; }
    // A guest's board: in memory only, never saved or renamed; and unless the
    // host lets guests keep a copy, not copied, exported or printed either
    void setGuest(bool on, bool keep = false);
    bool guest() const { return m_guest; }
    bool mayCopy() const { return !m_guest || m_guestKeep; }
    // View only: a step changes nothing (it is put back) and undo does nothing
    void setReadOnly(bool on);
    bool readOnly() const { return m_readOnly; }
    bool inStep() const { return m_depth > 0; }

    // ---- pages -----------------------------------------------------------------------
    static constexpr int kHere = INT_MIN;      // "the page shown here"
    // The newest board file this Whiteboard reads in full (board.cpp, toJson)
    static constexpr int kFileVersion = 3;
    int page() const { return m_page; }
    void setPage(int key);
    Q_INVOKABLE void showPageAt(int index);
    QVariantList pages() const;
    QList<int> pageKeys() const;               // in order; one at least
    int pageCount() const { return int(pageKeys().size()); }
    int pageIndex() const { return int(pageKeys().indexOf(m_page)); }
    Q_INVOKABLE QString pageName(int key) const;
    bool hasPage(int key) const;
    int pageOf(const Element &e) const;        // the page it shows on (-1: a page itself)
    bool onPage(const Element &e, int key = kHere) const;
    QList<int> idsOn(int key = kHere) const;
    quint64 pageStamp(int key) const;          // changes whenever anything on the page does
    // Changes, each a step: a new empty page (after the one shown, or at
    // `index`), shown here; a copy of a page, after it; a page and all on it
    // taken away (never the last one); its name; its place
    Q_INVOKABLE int addPage(int index = -1);
    Q_INVOKABLE int duplicatePage(int key);
    Q_INVOKABLE bool removePage(int key);
    Q_INVOKABLE void renamePage(int key, const QString &name);
    Q_INVOKABLE void movePage(int key, int toIndex);

    // ---- templates -------------------------------------------------------------
    // Blank, flowchart, mindmap, taskboard, meeting; drawn in the style given
    void applyTemplate(const QString &name, const Element &style);

  signals:
    void changed();
    void nameChanged();
    void pathChanged();             // opened, started, saved for the first time, or renamed
    void switched();                // another board is here now: opened, or a new one
    void saveStateChanged();
    void undoChanged();
    void loaded();                  // a different board (or undo) replaced the elements
    void pageChanged();             // a different page shown here
    void readOnlyChanged();
    void stepped(const QJsonObject &change);   // while shared: a step of this person's
    void stepEnded();               // a step (begin … commit or cancel) is over

  private:
    // One undo step: the elements as they were and became, by id (in one only:
    // added or taken away), and the order before and after
    struct Step {
        QHash<int, Element> before, after;
        QList<int> orderBefore, orderAfter;
        QString label;                  // its name, when it has one
        bool isEmpty() const { return before.isEmpty() && after.isEmpty() && orderBefore == orderAfter; }
    };
    Step diff(const QList<Element> &from, const QList<Element> &to) const;
    static void merge(Step &into, const Step &next);
    Step revert(const Step &step);      // undo and redo: what is still as the step left it
    void afterRevert(const Step &done);
    void reorder(const QList<int> &order);
    QJsonObject changeOf(const Step &step);
    void putPicture(const QString &id, const QByteArray &data, const QString &mime);
    void touched();
    void reindex() const;
    void refreshJumps();
    void scheduleSave();
    void setSaveState(const QString &state, const QString &error = QString());
    void layoutSide(int id, bool right, qreal x, qreal centreY, int level);
    qreal subtreeHeight(int id, int level) const;
    void dropUnusedPictures();
    int ensurePages();                  // Page elements for a board that had none; the first's number
    int pageElement(int key) const;     // a page's own element (-1: none)
    void checkPage();                   // the page shown is still there, or the nearest one
    void emitChanged();

    QList<Element> m_elements;
    mutable QHash<int, int> m_index;
    mutable bool m_indexStale = true;
    mutable QList<int> m_pageKeys;          // with m_index: the pages in order
    mutable QHash<int, int> m_pageIds;      // a page's number → its element
    int m_page = 0;
    int m_pageAt = 0;                       // where the page shown was, should it go
    QHash<QString, Picture> m_pictures;
    QList<Step> m_undo, m_redo;
    QList<Element> m_before;
    QString m_stepLabel;            // the name of the step being made
    QString m_mergeKey, m_lastMergeKey;
    QElapsedTimer m_mergeClock;
    int m_depth = 0;
    bool m_stepChanged = false;
    int m_nextId = 1;
    int m_nextGroup = 1;
    quint32 m_seedState = 0;
    quint64 m_rev = 0;
    int m_revision = 0;
    QString m_name, m_path, m_saveState = QStringLiteral("new"), m_saveError;
    bool m_dirty = false;
    bool m_fromPicture = false;
    bool m_autoSave = false;
    bool m_notifyPending = false;
    bool m_shared = false;
    bool m_guest = false;
    bool m_guestKeep = false;
    bool m_readOnly = false;
    bool m_autoSaveBeforeGuest = false;
    quint64 m_stamp = 0;
    QSet<QString> m_sharedPictures;     // while shared: the pictures the others have
    QVariantMap m_view;
    QTimer m_saveTimer;
};
}
