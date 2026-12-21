#pragma once
// SQLite's full-text search (FTS5) comparing text as Zirah's search does
// (textfold.h): a tokenizer "zirah" that folds the text (no capitals or
// accents, Arabic and Urdu letter forms alike, vowel marks and joiners left
// out, Urdu digits as digits) and hands it to one of SQLite's own tokenizers,
// named first:
//
//   CREATE VIRTUAL TABLE body USING fts5(text, tokenize='zirah unicode61 remove_diacritics 2')
//   CREATE VIRTUAL TABLE names USING fts5(name, tokenize='zirah trigram')
//
// Words keep their places in the original text, so snippet() and highlight()
// mark the words as they were written (with their vowel marks). The query is
// folded the same way, so كتاب finds کتاب and كِتَاب. Also a function
// zirah_fold(text) for plain SQL (instr(zirah_fold(name), ?)).
//
//   zirah::fts::install(db)     once per connection, before the tables are used
#include "textfold.h"

#include <QByteArray>
#include <QString>
#include <sqlite3.h>

#include <algorithm>
#include <vector>

namespace zirah::fts
{
namespace detail
{
struct Tokenizer
{
    fts5_tokenizer parent{};
    Fts5Tokenizer *instance = nullptr;
};

struct Call
{
    void *ctx;
    int (*xToken)(void *, int, const char *, int, int, int);
    const std::vector<int> *map;   // folded byte → original byte
};

inline fts5_api *api(sqlite3 *db)
{
    fts5_api *out = nullptr;
    sqlite3_stmt *s = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT fts5(?1)", -1, &s, nullptr) != SQLITE_OK) return nullptr;
    sqlite3_bind_pointer(s, 1, reinterpret_cast<void *>(&out), "fts5_api_ptr", nullptr);
    sqlite3_step(s);
    sqlite3_finalize(s);
    return out;
}

inline int create(void *userData, const char **args, int nArgs, Fts5Tokenizer **out)
{
    auto *fts = static_cast<fts5_api *>(userData);
    const char *parentName = nArgs > 0 ? args[0] : "unicode61";
    void *parentData = nullptr;
    auto *t = new Tokenizer;
    int rc = fts->xFindTokenizer(fts, parentName, &parentData, &t->parent);
    if (rc == SQLITE_OK) rc = t->parent.xCreate(parentData, nArgs > 1 ? args + 1 : nullptr, nArgs > 1 ? nArgs - 1 : 0, &t->instance);
    if (rc != SQLITE_OK) {
        delete t;
        return rc;
    }
    *out = reinterpret_cast<Fts5Tokenizer *>(t);
    return SQLITE_OK;
}

inline void destroy(Fts5Tokenizer *p)
{
    auto *t = reinterpret_cast<Tokenizer *>(p);
    if (t->instance) t->parent.xDelete(t->instance);
    delete t;
}

inline int token(void *ctx, int flags, const char *text, int n, int start, int end)
{
    auto *call = static_cast<Call *>(ctx);
    const std::vector<int> &map = *call->map;
    const int last = int(map.size()) - 1;
    return call->xToken(call->ctx, flags, text, n, map[size_t(qBound(0, start, last))], map[size_t(qBound(0, end, last))]);
}

inline int tokenize(Fts5Tokenizer *p, void *ctx, int flags, const char *text, int nText,
                    int (*xToken)(void *, int, const char *, int, int, int))
{
    auto *t = reinterpret_cast<Tokenizer *>(p);
    const QString original = QString::fromUtf8(text, nText);
    // Each original character's first byte (the text as SQLite has it)
    std::vector<int> originalByte(size_t(original.size()) + 1, nText);
    {
        int byte = 0;
        for (qsizetype i = 0; i < original.size(); ++i) {
            originalByte[size_t(i)] = byte;
            const char16_t c = original.at(i).unicode();
            if (QChar::isLowSurrogate(c)) continue;   // its high half counted 4
            byte += c < 0x80 ? 1 : c < 0x800 ? 2 : QChar::isHighSurrogate(c) ? 4 : 3;
        }
    }
    QList<int> from;
    const QString folded = zirah::fold(original, &from);
    const QByteArray utf8 = folded.toUtf8();
    // Each folded byte → where its character began in the original
    std::vector<int> map(size_t(utf8.size()) + 1, nText);
    {
        int byte = 0;
        for (qsizetype i = 0; i < folded.size(); ++i) {
            const char16_t c = folded.at(i).unicode();
            if (QChar::isLowSurrogate(c)) continue;
            const int len = c < 0x80 ? 1 : c < 0x800 ? 2 : QChar::isHighSurrogate(c) ? 4 : 3;
            const int at = originalByte[size_t(std::clamp<qsizetype>(from.at(i), 0, original.size()))];
            for (int k = 0; k < len && byte + k < int(map.size()); ++k) map[size_t(byte + k)] = at;
            byte += len;
        }
        map[size_t(utf8.size())] = originalByte[size_t(std::clamp<qsizetype>(from.value(folded.size(), int(original.size())), 0, original.size()))];
    }
    Call call{ctx, xToken, &map};
    return t->parent.xTokenize(t->instance, &call, flags, utf8.constData(), int(utf8.size()), token);
}

inline void foldFunction(sqlite3_context *ctx, int, sqlite3_value **argv)
{
    const auto *text = reinterpret_cast<const char *>(sqlite3_value_text(argv[0]));
    if (!text) {
        sqlite3_result_null(ctx);
        return;
    }
    const QByteArray out = zirah::fold(QString::fromUtf8(text, sqlite3_value_bytes(argv[0]))).toUtf8();
    sqlite3_result_text(ctx, out.constData(), int(out.size()), SQLITE_TRANSIENT);
}
}   // namespace detail

inline bool install(sqlite3 *db)
{
    fts5_api *fts = detail::api(db);
    if (!fts || fts->iVersion < 2) return false;
    fts5_tokenizer tokenizer{detail::create, detail::destroy, detail::tokenize};
    if (fts->xCreateTokenizer(fts, "zirah", fts, &tokenizer, nullptr) != SQLITE_OK) return false;
    return sqlite3_create_function(db, "zirah_fold", 1, SQLITE_UTF8 | SQLITE_DETERMINISTIC | SQLITE_INNOCUOUS, nullptr,
                                   detail::foldFunction, nullptr, nullptr)
        == SQLITE_OK;
}
}   // namespace zirah::fts
