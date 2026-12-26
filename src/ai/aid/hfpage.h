// What Hugging Face's answers say about a model (Add a model › from Hugging
// Face): the .gguf files of a model's page, and the .gguf copies of a model
// that has none. Only the reading of the answers, from what came, so the
// fuzz test (src/fuzz/ai) reads them the way zirah-aid's lookUp() and
// copiesOf() do (moved here from aid.cpp, 25 Dec 2026).
#pragma once

#include "gguf.h"

#include <QByteArray>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QRegularExpression>
#include <QString>

#include <functional>

namespace hf {

// How a file is packed ("Q4_K_M"), for telling a page's files apart
inline QString quantOf(const QString &f)
{
    const QRegularExpressionMatch m = QRegularExpression(QStringLiteral("[-_.]((?:i?q\\d[\\w]*)|f16|bf16|f32)\\.gguf$"), QRegularExpression::CaseInsensitiveOption).match(f);
    return m.hasMatch() ? m.captured(1).toUpper() : QString();
}

// "owner/name", as Hugging Face names a model
inline bool isRepo(const QString &repo)
{
    static const QRegularExpression name(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._-]{0,95}/[A-Za-z0-9][A-Za-z0-9._-]{0,95}$"));
    return name.match(repo).hasMatch();
}

// A model page's files (api/models/REPO/revision/REV?blobs=true, its
// "siblings"): every .gguf one for the window (files, at most 200), and of
// those the ones that can be added (kept: path, bytes, sha256). fits(needGB):
// can this computer give a model that much memory?
// When the page has the model itself (not only helpers, notes and picture
// parts) and none of its files fits, tooBig, with the least and the most
// memory they need (0.9.9; the user, 26 Dec 2026: DeepSeek V4 Flash's page,
// 87 to 165 GB, offered only its 3.8 GB helper, which was downloaded for 11
// minutes and dropped). A model in parts counts with all its parts.
// A helper (gguf.h) is told by the kind of model Hugging Face read from the
// page's files ("gguf": {"architecture": …}, 0.9.10) where the names don't
// tell the files apart: a page of helpers (z-lab's DFlash2, an EAGLE3 or a
// Gemma 4 assistant page, or one whose only file is "dspark-…") is all
// helpers, and a page whose every file carries "MTP" (DavidAU's "…-MTP-GGUF"
// pages: the model with its MTP layers, 26 Dec 2026) has none. The names
// decide where only some carry the word (DeepSeek V4 Flash's MTP file beside
// the model), or when Hugging Face read nothing. Whatever is downloaded is
// looked at again by its header (AiService::readDownload)
struct Files {
    QJsonArray files, kept;
    bool tooBig = false;
    double needLeast = 0, needMost = 0;
};
namespace detail {
// A file's size as the answer gives it, or 0 (a size no whole number holds,
// 1e30 say, made a qint64 of it was undefined, found by fuzz-ai-hfpage on
// 25 Dec 2026: only sizes a double holds exactly, far past any model, become
// bytes; the rest no size)
inline qint64 sizeOf(const QJsonObject &s)
{
    const double size = s.value(QLatin1String("lfs")).toObject().value(QLatin1String("size")).toDouble(s.value(QLatin1String("size")).toDouble());
    return size > 0 && size < double(qint64(1) << 53) ? qint64(size) : 0;
}
} // namespace detail
inline Files pageFiles(const QJsonObject &info, const std::function<bool(double)> &fits)
{
    Files out;
    QJsonArray &files = out.files, &kept = out.kept;
    static const QRegularExpression splitPart(QStringLiteral("-(\\d{5})-of-(\\d{5})\\.gguf$"), QRegularExpression::CaseInsensitiveOption);
    const QJsonArray siblings = info.value(QLatin1String("siblings")).toArray();
    // A model in parts: all its parts' bytes, by the path of its first part
    QHash<QString, qint64> whole;
    for (const QJsonValue &v : siblings) {
        const QString path = v.toObject().value(QLatin1String("rfilename")).toString();
        const QRegularExpressionMatch split = splitPart.match(path);
        if (!split.hasMatch() || path.size() > 300) continue;
        const QString first = path.left(split.capturedStart(1)) + QStringLiteral("00001") + path.mid(split.capturedEnd(1));
        const qint64 bytes = detail::sizeOf(v.toObject());
        qint64 &sum = whole[first];
        if (bytes > 0 && sum < (qint64(1) << 53) - bytes) sum += bytes;
    }
    // Do the helper words tell this page's files apart?
    auto isModelFile = [](const QString &base) {
        static const QRegularExpression notes(QStringLiteral("(^|[-_.])imatrix([-_.]|$)|mmproj"), QRegularExpression::CaseInsensitiveOption);
        return base.endsWith(QLatin1String(".gguf"), Qt::CaseInsensitive) && !notes.match(base).hasMatch();
    };
    int named = 0, plain = 0;
    for (const QJsonValue &v : siblings) {
        const QString base = v.toObject().value(QLatin1String("rfilename")).toString().section(QLatin1Char('/'), -1);
        if (isModelFile(base)) ++(gguf::helperName(base) ? named : plain);
    }
    const QString kind = info.value(QLatin1String("gguf")).toObject().value(QLatin1String("architecture")).toString();
    const bool byName = kind.isEmpty() || (named > 0 && plain > 0);
    const bool allHelpers = !byName && gguf::helperArch(kind);
    bool aModel = false, oneFits = false;
    for (const QJsonValue &v : siblings) {
        const QJsonObject s = v.toObject();
        const QString path = s.value(QLatin1String("rfilename")).toString();
        if (!path.endsWith(QLatin1String(".gguf"), Qt::CaseInsensitive) || path.contains(QLatin1String("..")) || path.size() > 300) continue;
        const QJsonObject lfs = s.value(QLatin1String("lfs")).toObject();
        const QString sha = lfs.value(QLatin1String("sha256")).toString(lfs.value(QLatin1String("oid")).toString());
        qint64 bytes = detail::sizeOf(s);
        if (bytes <= 0) continue;
        const QString base = path.section(QLatin1Char('/'), -1);
        const QRegularExpressionMatch split = splitPart.match(base);
        // (a model in parts is shown with its whole size: what it needs)
        if (split.hasMatch() && whole.value(path) > bytes) bytes = whole.value(path);
        QJsonObject f{{"path", path}, {"bytes", bytes}, {"quant", quantOf(base)}};
        // (whyKey: what it is in a word, for the window's own words; why: the same in English)
        static const QRegularExpression imatrix(QStringLiteral("(^|[-_.])imatrix([-_.]|$)"), QRegularExpression::CaseInsensitiveOption);
        if (base.contains(QLatin1String("mmproj"), Qt::CaseInsensitive)) {
            f.insert(QStringLiteral("why"), QStringLiteral("The picture-reading part of another model"));
            f.insert(QStringLiteral("whyKey"), QStringLiteral("picture"));
        } else if (allHelpers || (byName && gguf::helperName(base))) {
            // A draft that makes another model answer quicker (0.9.8: Muse-Glimmer's
            // page has a dflash- one beside the model), not a model to talk to
            f.insert(QStringLiteral("why"), QStringLiteral("A helper that makes another model quicker, not a model of its own"));
            f.insert(QStringLiteral("whyKey"), QStringLiteral("helper"));
        } else if (imatrix.match(base).hasMatch()) {
            // The notes llama.cpp's quantizer made the smaller files from (bartowski's pages)
            f.insert(QStringLiteral("why"), QStringLiteral("Notes used to make the smaller files, not a model"));
            f.insert(QStringLiteral("whyKey"), QStringLiteral("imatrix"));
        } else if (split.hasMatch()) {
            if (split.captured(1).toInt() != 1) continue;   // one line for a model in parts
            f.insert(QStringLiteral("parts"), split.captured(2).toInt());
            f.insert(QStringLiteral("why"), QStringLiteral("Comes in %1 files: Zirah takes models in one file").arg(split.captured(2).toInt()));
            f.insert(QStringLiteral("whyKey"), QStringLiteral("parts"));
        } else if (!QRegularExpression(QStringLiteral("^[0-9a-f]{64}$")).match(sha).hasMatch()) {
            f.insert(QStringLiteral("why"), QStringLiteral("Hugging Face gives no fingerprint to check it by"));
            f.insert(QStringLiteral("whyKey"), QStringLiteral("nosha"));
        }
        const double need = gguf::needGB(bytes);
        const bool fit = fits(need);
        f.insert(QStringLiteral("needGB"), need);
        f.insert(QStringLiteral("memText"), QStringLiteral("%1 GB").arg(gguf::memoryFor(need)));
        f.insert(QStringLiteral("fits"), fit);
        files.append(f);
        if (!f.contains(QLatin1String("why"))) kept.append(QJsonObject{{"path", path}, {"bytes", bytes}, {"sha256", sha}});
        // The model itself: a file of it, whole or in parts, with or without a fingerprint
        const QString whyKey = f.value(QLatin1String("whyKey")).toString();
        if (whyKey.isEmpty() || whyKey == u"parts" || whyKey == u"nosha") {
            out.needLeast = aModel ? qMin(out.needLeast, need) : need;
            out.needMost = aModel ? qMax(out.needMost, need) : need;
            aModel = true;
            oneFits = oneFits || fit;
        }
        if (files.size() >= 200) break;
    }
    out.tooBig = aModel && !oneFits;
    return out;
}

// A model's .gguf copies (api/models?filter=base_model:quantized:REPO's
// answer, the most downloaded first): its makers' own copies first, then the
// rest, at most 6; only names
inline QJsonArray copies(const QByteArray &body, const QString &repo)
{
    const QString owner = repo.section(QLatin1Char('/'), 0, 0);
    QJsonArray makers, others;
    for (const QJsonValue &v : QJsonDocument::fromJson(body).array()) {
        const QJsonObject m = v.toObject();
        const QString id = m.value(QLatin1String("id")).toString();
        if (!isRepo(id) || id == repo || m.value(QLatin1String("private")).toBool()) continue;
        const bool own = id.section(QLatin1Char('/'), 0, 0).compare(owner, Qt::CaseInsensitive) == 0;
        (own ? makers : others).append(QJsonObject{{"repo", id}, {"downloads", m.value(QLatin1String("downloads")).toDouble()}, {"makers", own}});
    }
    QJsonArray copies;
    for (const QJsonValue &v : makers) if (copies.size() < 6) copies.append(v);
    for (const QJsonValue &v : others) if (copies.size() < 6) copies.append(v);
    return copies;
}

} // namespace hf
