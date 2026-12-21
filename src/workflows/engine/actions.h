#pragma once
// What each box does to the files that reach it (catalog.h lists them).
// Internal to zirah-workflow-run and the tests.
#include "flow.h"
#include "run.h"

#include <QList>
#include <QRectF>
#include <QSize>
#include <QSizeF>
#include <QString>
#include <QVariantMap>
#include <functional>
#include <memory>

namespace pdfrender { class Client; }

namespace wf
{
struct ActionContext
{
    const Node *node = nullptr;
    QVariantMap set;               // the box's settings with defaults
    QString dir;                   // this box's own folder inside the run's folder
    bool tryOnly = false;
    NodeResult *result = nullptr;  // notes and samples go here
    std::function<bool()> cancelled;
    std::function<pdfrender::Client *()> pdf;   // the safe PDF reader, started when first needed
    QString flowName;
};

struct ActionOutcome
{
    QList<Item> yes;               // what goes on (out of yes, for an If)
    QList<Item> no;                // an If's no
    QString error;                 // plain words: the run stops here
    QString code;                  // unplugged | notfound | noroom | denied | failed | refused
};

ActionOutcome runAction(ActionContext &ctx, const QList<Item> &items);

// A PDF of JPEG pictures, one a page: each {jpeg bytes, pixel size, page size in points}
struct JpegPage
{
    QByteArray jpeg;
    QSize pixels;
    QSizeF page;                   // points
    QRectF place;                  // where on the page, in points (y from the top)
    bool gray = false;
};
QByteArray pdfOfJpegs(const QList<JpegPage> &pages);
}
