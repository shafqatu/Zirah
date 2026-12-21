#pragma once
// The print sheet's pages: a PDF's page count and pictures of its pages,
// drawn by Zirah's safe PDF reader (zirah-pdf-render, src/common/pdfrender):
// no app that shows the sheet parses the PDF itself, and the reader has no
// network and no files but this one. A store app's finished document (the
// print portal) is previewed the same way.
//
//   PrintPages { id: pages; document: "/run/user/1000/…/document-1.pdf" }
//   PrintPage { pages: pages; index: 4; grey: true }   // one page, fitted in the item
//
// One reader per PrintPages, started on first use; pictures are cached by
// page and size while the document stays the same.
#include <QCache>
#include <QHash>
#include <QImage>
#include <QMutex>
#include <QObject>
#include <QPointer>
#include <QQuickPaintedItem>
#include <QSet>
#include <QThreadPool>
#include <QtQml/qqmlregistration.h>

#include <memory>

namespace pdfrender { class Client; }

class PrintPages : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString document READ document WRITE setDocument NOTIFY documentChanged)
    Q_PROPERTY(int count READ count NOTIFY loaded)            // pages; 0 until known
    // "" (no document), loading, ok, error (not a PDF it can read, or it stopped the reader), password
    Q_PROPERTY(QString status READ status NOTIFY loaded)
    Q_PROPERTY(QString problem READ problem NOTIFY loaded)
    Q_PROPERTY(qreal aspect READ aspect NOTIFY aspectChanged) // the first page's width / height

  public:
    explicit PrintPages(QObject *parent = nullptr);
    ~PrintPages() override;

    QString document() const { return m_document; }
    void setDocument(const QString &path);
    int count() const { return m_count; }
    QString status() const { return m_status; }
    QString problem() const { return m_problem; }
    qreal aspect() const { return m_aspect; }

    /** A page fitted in a size × size box: cached, or null and asked for (pageReady follows). */
    QImage page(int index, int size);

  signals:
    void documentChanged();
    void loaded();
    void aspectChanged();
    void pageReady(int index);

  public:
    struct Shared;

  private:
    void load();
    std::shared_ptr<Shared> m_shared;
    QString m_document;
    QString m_status;
    QString m_problem;
    int m_count = 0;
    qreal m_aspect = 210.0 / 297.0;
    QHash<QString, QImage> m_cache;            // "index/size"
    QSet<QString> m_asked;
};

class PrintPage : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(PrintPages *pages READ pages WRITE setPages NOTIFY changed)
    Q_PROPERTY(int index READ index WRITE setIndex NOTIFY changed)
    Q_PROPERTY(bool grey READ grey WRITE setGrey NOTIFY changed)
    Q_PROPERTY(bool ready READ ready NOTIFY readyChanged)

  public:
    explicit PrintPage(QQuickItem *parent = nullptr);
    PrintPages *pages() const { return m_pages; }
    void setPages(PrintPages *p);
    int index() const { return m_index; }
    void setIndex(int i);
    bool grey() const { return m_grey; }
    void setGrey(bool on);
    bool ready() const { return m_ready; }
    void paint(QPainter *painter) override;

  signals:
    void changed();
    void readyChanged();

  protected:
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;

  private:
    int wantedSize() const;
    QPointer<PrintPages> m_pages;
    int m_index = 0;
    bool m_grey = false;
    bool m_ready = false;
};
