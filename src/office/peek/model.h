#pragma once
// What zirah-office-peek finds in an office file (Word, Excel, PowerPoint,
// OpenDocument), read from its bytes in the sealed process: the words in
// their order with the little that shapes a page (headings, lists, bold,
// tables, pictures), a spreadsheet's cells, a deck's slides, the picture the
// file carries of itself, and the facts Zirah Office shows before anything
// else: macros, pictures and data it would fetch from outside, web links,
// a password lock. Nothing here runs, fetches or writes anything.
#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QSizeF>
#include <QString>
#include <QStringList>

namespace office
{
struct Run
{
    QString text;
    bool bold = false, italic = false, underline = false;
    QString link;   // a web link's address (shown, never followed)
};

struct Block
{
    enum Kind { Para, Title, Subtitle, Heading, Bullet, Table, Picture, OutsidePicture };
    Kind kind = Para;
    int level = 1;                  // a heading's level, a list item's depth
    int align = 0;                  // 0 left, 1 centre, 2 right
    QList<Run> runs;                // the words (paragraphs, headings, list items)
    QList<QStringList> cells;       // a table's rows
    QString picture;                // Picture: its name in Doc::pictures; OutsidePicture: the address
    QSizeF size;                    // a picture's size in pixels at 96 dpi, when the file says
};

struct Slide
{
    QString title;
    bool centred = false;           // a title slide
    QList<Block> body;              // paragraphs and list items
    QStringList pictures;           // names in Doc::pictures
    QString background;             // "#RRGGBB" when the slide has a plain one
};

struct Sheet
{
    QString name;
    QList<QStringList> rows;        // the first rows and columns
    QList<QList<bool>> numeric;     // which cells are numbers (shown on the right)
};

struct Doc
{
    bool ok = false;
    QString error;                  // why it couldn't be read
    QString format;                 // docx, xlsx, pptx, odt, ods, odp, doc, xls, ppt, rtf …
    QString kind;                   // document, sheet, slides
    QString title;
    QString font;                   // the body font, as Zirah has it (Calibri → Carlito …)
    QList<Block> blocks;            // a document's
    QList<Slide> slides;            // a deck's
    QList<Sheet> sheets;            // a workbook's
    QSizeF slideSize{960, 540};     // a deck's slide shape (pixels at 96 dpi)
    QHash<QString, QByteArray> pictures;   // pictures inside the file, by name (capped)
    QByteArray ownPicture;          // the picture the file carries of itself
    int macros = 0;                 // macro modules (or 1 when there's code but it can't be counted)
    QString macroKind;              // "VBA", "Basic", …
    int macroHooks = 0;             // events that would start them (opening, closing …)
    QStringList outsidePictures;    // pictures it would fetch from outside
    QStringList links;              // web links in the words
    int outsideData = 0;            // linked data: other workbooks, OLE links, WEBSERVICE
    bool locked = false;            // needs a password
    bool legacy = false;            // an old binary file (.doc, .xls, .ppt): no words here
    int words = 0;
};

/** Read a file's bytes; `name` only helps tell the kind (the bytes decide). */
Doc read(const QByteArray &bytes, const QString &name);

/** The facts, as JSON for Zirah Office and Files. */
QJsonObject facts(const Doc &doc);

/** Read far more of a file than the first pages (whole long documents, big sheets); before read(). */
void readMore();

/** All its words in their order, and a workbook's cells: what Files compares two versions of a file by. */
QJsonObject words(const Doc &doc);

/** True for the zip kinds whose macros can be taken out (strip.h) */
bool canStrip(const Doc &doc);
}
