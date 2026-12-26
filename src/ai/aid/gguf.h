// Reading what a .gguf model file says about itself (the person's own models,
// 0.9.6: "i should be able to include any model my choice", 21 Dec 2026):
// its name, kind, how much it reads at once and its chat format, from the
// header at the start of the file. The file is the person's, not Zirah's, so
// every length is checked against what's left of the file and a few limits
// before anything is read, and a file that breaks one is refused.
//
// The header (https://github.com/ggml-org/ggml/blob/master/docs/gguf.md):
// "GGUF", version (u32, 2 or 3), tensor count (u64), key count (u64), then
// each key: name (u64 length + bytes), type (u32), value. Strings are a u64
// length + bytes; arrays are an item type (u32), a count (u64) and the items.
// All little-endian.
#pragma once

#include <QHash>
#include <QIODevice>
#include <QRegularExpression>
#include <QString>
#include <QtEndian>

#include <cmath>

namespace gguf {

struct Info {
    bool ok = false;
    QString why;            // when not ok: for the person, in plain words
    quint32 version = 0;
    QString arch;           // general.architecture (llama, qwen3, gptoss, clip…)
    QString type;           // general.type: model, adapter, mmproj… ("" in older files)
    QString name;           // general.name
    QString basename;       // general.basename
    QString sizeLabel;      // general.size_label ("8B", "20B")
    QString license;        // general.license
    QString author;         // general.organization, else general.author
    qint64 ctx = 0;         // <arch>.context_length
    bool shaped = false;    // <arch>.context_length, .embedding_length and .block_count: llama.cpp loads no model without them
    QString chatTemplate;   // tokenizer.chat_template
    int splitCount = 0;     // split.count: a model in several files
    qint64 headerBytes = 0; // how far the keys went
    qint64 blocks = 0;      // <arch>.block_count: its layers
    qint64 nextn = 0;       // <arch>.nextn_predict_layers: how many of them guess the words after the next (MTP);
                            // a head on its own may give it under its model's name (deepseek4.*), or as mtp_layer_count
    bool mtpOnly = false;   // only those layers, none of the model's own: a helper (see read())
};

// Limits: no real model comes near them
constexpr qint64 kMaxKeys = 100000;
constexpr qint64 kMaxKeyName = 65535;
constexpr qint64 kMaxString = 16 << 20;     // a chat format is some KB
constexpr qint64 kMaxItems = 50000000;      // a vocabulary is some 100,000s
constexpr qint64 kMaxTensors = 1000000;     // a big model has some 1,000s
constexpr qint64 kMaxTensorName = 4096;     // llama.cpp's are at most 64

enum Type : quint32 { U8, I8, U16, I16, U32, I32, F32, Bool, String, Array, U64, I64, F64 };

namespace detail {
struct Reader {
    QIODevice &dev;
    qint64 size;
    bool bad = false;
    qint64 left() const { return size - dev.pos(); }
    bool need(qint64 n) {
        if (bad || n < 0 || n > left()) bad = true;
        return !bad;
    }
    template <class T> T num() {
        if (!need(sizeof(T))) return T{};
        char b[sizeof(T)];
        if (dev.read(b, sizeof(T)) != qint64(sizeof(T))) { bad = true; return T{}; }
        return qFromLittleEndian<T>(b);
    }
    QByteArray bytes(qint64 n, qint64 limit) {
        if (n > limit || !need(n)) { bad = true; return {}; }
        const QByteArray b = dev.read(n);
        if (b.size() != n) bad = true;
        return b;
    }
    void skip(qint64 n) {
        if (!need(n)) return;
        if (dev.skip(n) != n) bad = true;
    }
};
inline qint64 width(quint32 t)
{
    switch (t) {
    case U8: case I8: case Bool: return 1;
    case U16: case I16: return 2;
    case U32: case I32: case F32: return 4;
    case U64: case I64: case F64: return 8;
    default: return 0;
    }
}
// A value not wanted: stepped over (arrays of strings one by one)
inline void skipString(Reader &r)
{
    const quint64 n = r.num<quint64>();
    if (n > quint64(kMaxString)) { r.bad = true; return; }
    r.skip(qint64(n));
}
inline void skipAny(Reader &r, quint32 t, int depth)
{
    if (r.bad) return;
    if (t == String) { skipString(r); return; }
    if (t == Array && depth < 2) {
        const quint32 it = r.num<quint32>();
        const quint64 n = r.num<quint64>();
        if (n > quint64(kMaxItems)) { r.bad = true; return; }
        if (const qint64 w = width(it)) {
            if (quint64(r.left()) / quint64(w) < n) { r.bad = true; return; }
            r.skip(qint64(n) * w);
            return;
        }
        for (quint64 i = 0; i < n && !r.bad; ++i) skipAny(r, it, depth + 1);
        return;
    }
    if (const qint64 w = width(t)) { r.skip(w); return; }
    r.bad = true;
}
inline qint64 integer(Reader &r, quint32 t)
{
    switch (t) {
    case U8: return r.num<quint8>();
    case I8: return r.num<qint8>();
    case U16: return r.num<quint16>();
    case I16: return r.num<qint16>();
    case U32: return r.num<quint32>();
    case I32: return r.num<qint32>();
    case U64: { const quint64 v = r.num<quint64>(); return v > quint64(1) << 40 ? 0 : qint64(v); }
    case I64: return r.num<qint64>();
    default: skipAny(r, t, 0); return 0;
    }
}
// After the keys, the list of the file's tensors: each a name, its number of
// dimensions (u32), their sizes (u64 each), its kind (u32) and where it is
// (u64). 1 when a tensor's name starts with prefix, 0 when none does, -1 when
// it can't be told (a list longer than the file, a name or a count past the
// limits): nothing is decided from that
inline int anyTensorStarting(Reader &r, quint64 tensors, const QByteArray &prefix)
{
    if (tensors > quint64(kMaxTensors)) return -1;
    for (quint64 t = 0; t < tensors; ++t) {
        const quint64 n = r.num<quint64>();
        if (r.bad || n > quint64(kMaxTensorName)) return -1;
        const QByteArray name = r.bytes(qint64(n), kMaxTensorName);
        const quint32 dims = r.num<quint32>();
        if (r.bad || dims > 8) return -1;
        r.skip(qint64(dims) * 8 + 4 + 8);
        if (r.bad) return -1;
        if (name.startsWith(prefix)) return 1;
    }
    return 0;
}
} // namespace detail

// Reads the header from where the device is (its start); size: the file's size
inline Info read(QIODevice &dev, qint64 size)
{
    Info info;
    detail::Reader r{dev, size};
    if (r.bytes(4, 4) != "GGUF") {
        info.why = QStringLiteral("This isn’t a model file: models for Zirah are .gguf files.");
        return info;
    }
    info.version = r.num<quint32>();
    if (info.version < 2 || info.version > 3) {
        info.why = QStringLiteral("This .gguf file is of a kind Zirah can’t read (version %1).").arg(info.version);
        return info;
    }
    const quint64 tensors = r.num<quint64>();
    const quint64 keys = r.num<quint64>();
    if (keys > quint64(kMaxKeys)) r.bad = true;
    QString ctxKey;
    QHash<QString, qint64> numbers;     // every "*.context_length" and the like, till the architecture is known
    for (quint64 k = 0; k < keys && !r.bad; ++k) {
        const QString key = QString::fromUtf8(r.bytes(qint64(r.num<quint64>()), kMaxKeyName));
        const quint32 t = r.num<quint32>();
        if (r.bad) break;
        auto text = [&](QString &into, qint64 limit) {
            if (t != String) { detail::skipAny(r, t, 0); return; }
            into = QString::fromUtf8(r.bytes(qint64(r.num<quint64>()), limit));
        };
        if (key == u"general.architecture") text(info.arch, 256);
        else if (key == u"general.type") text(info.type, 256);
        else if (key == u"general.name") text(info.name, 4096);
        else if (key == u"general.basename") text(info.basename, 4096);
        else if (key == u"general.size_label") text(info.sizeLabel, 256);
        else if (key == u"general.license") text(info.license, 4096);
        else if (key == u"general.organization" || (key == u"general.author" && info.author.isEmpty())) text(info.author, 4096);
        else if (key == u"tokenizer.chat_template") text(info.chatTemplate, kMaxString);
        else if (key == u"split.count") info.splitCount = int(detail::integer(r, t));
        else if (key.endsWith(QLatin1String(".context_length")) || key.endsWith(QLatin1String(".embedding_length"))
                 || key.endsWith(QLatin1String(".block_count")) || key.endsWith(QLatin1String(".nextn_predict_layers"))
                 || key.endsWith(QLatin1String(".mtp_layer_count")))
            numbers.insert(key, detail::integer(r, t));
        else detail::skipAny(r, t, 0);
    }
    if (r.bad) {
        info.why = QStringLiteral("This .gguf file is damaged or not whole.");
        return info;
    }
    info.ctx = numbers.value(info.arch + QStringLiteral(".context_length"));
    info.shaped = !info.arch.isEmpty() && numbers.contains(info.arch + QStringLiteral(".context_length"))
                  && numbers.contains(info.arch + QStringLiteral(".embedding_length")) && numbers.contains(info.arch + QStringLiteral(".block_count"));
    info.blocks = numbers.value(info.arch + QStringLiteral(".block_count"));
    info.nextn = numbers.value(info.arch + QStringLiteral(".nextn_predict_layers"));
    // A head on its own under another name (0.9.10: the real DeepSeek V4 Flash
    // head says it's "deepseek4_mtp_support" and keeps deepseek4.nextn_predict_layers
    // and deepseek4.mtp_layer_count): its MTP layers, wherever they're named
    if (info.nextn <= 0)
        for (auto it = numbers.cbegin(); it != numbers.cend(); ++it)
            if (it.key().endsWith(QLatin1String(".nextn_predict_layers")) || it.key().endsWith(QLatin1String(".mtp_layer_count")))
                info.nextn = qMax(info.nextn, it.value());
    info.headerBytes = dev.pos();
    info.ok = true;
    // A multi-token prediction head on its own (0.9.9; the user, 26 Dec 2026,
    // on 0.9.8: DeepSeek V4 Flash's page had its "MTP" file beside the model,
    // the only one that fit, and it was taken for a model): its layers are all
    // such layers, or the first of the model's own (blk.0) isn't in it. That's
    // how llama.cpp tells such a file (llama-model.cpp, nextn_flags). Only
    // when the file says it has such layers; a list that can't be read
    // decides nothing (the keys did: it's a whole model file or refused).
    // A file that doesn't say how many layers its model has (the DeepSeek
    // head, all mtp.0.*) is looked at the same way
    if (info.nextn > 0 && info.splitCount <= 1) {
        if (info.blocks > 0 && info.nextn >= info.blocks) info.mtpOnly = true;
        else if (tensors > 0) info.mtpOnly = detail::anyTensorStarting(r, tensors, QByteArrayLiteral("blk.0.")) == 0;
    }
    return info;
}

// A helper that makes another model answer quicker (speculative decoding),
// by what its file is (0.9.10): llama.cpp runs these kinds only beside the
// model they belong to, whose context they take ("requires ctx_other",
// llama-context.cpp; 1.1.0 knows eagle3, dflash and gemma4-assistant), and a
// kind its maker named after multi-token prediction ("deepseek4_mtp_support").
// Read from the real files on 26 Dec 2026: the Muse Glimmer DFlash2 helper
// says dflash, not its model's kind (0.9.8 took it by its name)
inline bool helperArch(const QString &arch)
{
    static const QRegularExpression mtp(QStringLiteral("(^|[_-])(mtp|nextn)([_-]|$)"), QRegularExpression::CaseInsensitiveOption);
    return arch == u"eagle3" || arch == u"dflash" || arch == u"gemma4-assistant" || mtp.match(arch).hasMatch();
}
inline bool isHelper(const Info &i) { return i.ok && (helperArch(i.arch) || i.mtpOnly); }

// The same by a file's name, where nothing else is known yet: a model page's
// files before any is downloaded (hfpage.h, which uses it only when the word
// tells the page's files apart). 0.9.8 (the user, 25 Dec, added "Muse
// Glimmer 1.5 30B DFlash2 drafter" on 0.9.7) and 0.9.9 (the user, 26 Dec, on
// 0.9.8: DeepSeek-V4-Flash-MTP-Q4K-Q8_0-F32.gguf, the only file of its page
// that fit, was downloaded for 11 minutes and dropped): DFlash, drafts, "MTP"
// and "NextN" (multi-token prediction), and EAGLE's with its number (EAGLE3:
// a plain "Eagle" is RWKV's chat model). A downloaded file's name decides
// nothing (0.9.10): whole models are named "…-MTP-GGUF" for the MTP layers
// they carry
inline bool helperName(const QString &s)
{
    static const QRegularExpression word(QStringLiteral("(^|[^a-z0-9])(dflash[0-9]*|drafter|draft|mtp[0-9]*|nextn[0-9]*|eagle[0-9]+)([^a-z0-9]|$)"),
                                         QRegularExpression::CaseInsensitiveOption);
    return word.match(s).hasMatch();
}
inline const QString kHelper = QStringLiteral("This is a helper that makes another model quicker, not a model of its own. Add the model it belongs to.");

// Can it hold a conversation here? "" when it can, else why not (for the person)
inline QString refusal(const Info &i)
{
    if (!i.ok) return i.why;
    if (isHelper(i)) return kHelper;
    if (i.splitCount > 1)
        return QStringLiteral("This model comes in %1 files. Choose one that comes in a single file.").arg(i.splitCount);
    if (i.type == u"adapter")
        return QStringLiteral("This is an add-on for another model (a LoRA), not a model.");
    if (i.type == u"mmproj" || i.arch == u"clip")
        return QStringLiteral("This is the picture-reading part of another model, not a model.");
    if (i.arch.isEmpty())
        return QStringLiteral("This .gguf file doesn’t say what kind of model it is.");
    if (i.arch.contains(QLatin1String("bert")) || i.arch == u"t5encoder")
        return QStringLiteral("This model turns words into numbers for searching; it can’t hold a conversation.");
    if (!i.shaped)
        return QStringLiteral("This .gguf file lacks what every model file has (its size and layers), so it can’t be loaded.");
    if (i.chatTemplate.trimmed().isEmpty())
        return QStringLiteral("This model has no chat format, so it can’t hold a conversation. Look for its “Instruct” or “Chat” file.");
    return {};
}

// Thinking first: a chat format that switches it on and off (Qwen3's
// enable_thinking) can be asked to; one that always reasons (gpt-oss's
// channels) reasons a little ("low")
inline bool switchableThinking(const Info &i) { return i.chatTemplate.contains(QLatin1String("enable_thinking")); }
inline bool alwaysReasons(const Info &i) { return i.chatTemplate.contains(QLatin1String("<|channel|>")) || i.chatTemplate.contains(QLatin1String("reasoning_effort")); }

// The memory a model of this size needs while it answers (the file, a tenth
// more, and 1 GB for 8,192 pieces of conversation), as Zirah's list has it
inline double needGB(qint64 bytes)
{
    const double g = double(bytes) / double(qint64(1) << 30);
    return qMax(1.0, std::ceil((g * 1.1 + 1.0) * 2) / 2);
}
// The memory to have for it: a computer gives a model at most half its memory and 1 GB
inline int memoryFor(double need)
{
    for (int m : {4, 8, 12, 16, 24, 32, 48, 64, 96, 128, 192, 256})
        if (need <= m / 2.0 + 1) return m;
    return 512;
}

} // namespace gguf
