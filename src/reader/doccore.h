#pragma once
// What a PdfDocument shares with the page renderer's worker threads: its safe
// reader (pdfrender::Client: the document lives in that process, never in
// Zirah Reader's own), and the page sizes the reader reported, so a picture
// that comes back can be checked against the size that was asked for. The
// client lets one request through at a time, so renders and edits take
// turns as they did with Poppler in this process.
#include "client.h"

#include <QHash>
#include <QMutex>
#include <QSizeF>
#include <QVector>
#include <memory>

struct DocCore
{
    pdfrender::Client reader;

    void setSizes(const QVector<QSizeF> &sizes)
    {
        QMutexLocker l(&lock);
        m_sizes = sizes;
    }
    QSizeF pageSize(int page)
    {
        QMutexLocker l(&lock);
        return page >= 0 && page < m_sizes.size() ? m_sizes.at(page) : QSizeF();
    }

  private:
    QMutex lock;
    QVector<QSizeF> m_sizes;
};

namespace cores
{
/** Register a document for the renderer; returns its id. */
int add(const std::shared_ptr<DocCore> &core);
std::shared_ptr<DocCore> get(int id);
void remove(int id);
}
