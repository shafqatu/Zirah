// The AI service's pure parts: the person's wishes for a chat (wishes.h),
// what an own model's .gguf file says about itself (gguf.h), read from files
// made here, whole, cut short and lying about their lengths, and what a
// Hugging Face page's answer says about its files (hfpage.h), and how much
// memory the AI may use (memshare.h, 0.9.11)
#include "gguf.h"
#include "hfpage.h"
#include "memshare.h"
#include "pace.h"
#include "trouble.h"
#include "wishes.h"

#include <QBuffer>
#include <QJsonArray>
#include <QJsonObject>
#include <QTest>

namespace {
// A .gguf header, written the way the format has it
struct Writer {
    QByteArray b;
    template <class T> void num(T v) { char x[sizeof(T)]; qToLittleEndian<T>(v, x); b.append(x, sizeof(T)); }
    void str(const QByteArray &s) { num<quint64>(quint64(s.size())); b.append(s); }
    void kvString(const QByteArray &k, const QByteArray &v) { str(k); num<quint32>(gguf::String); str(v); }
    void kvU32(const QByteArray &k, quint32 v) { str(k); num<quint32>(gguf::U32); num<quint32>(v); }
    void kvStrings(const QByteArray &k, const QList<QByteArray> &items) {
        str(k); num<quint32>(gguf::Array); num<quint32>(gguf::String); num<quint64>(quint64(items.size()));
        for (const QByteArray &i : items) str(i);
    }
    void kvFloats(const QByteArray &k, int n) {
        str(k); num<quint32>(gguf::Array); num<quint32>(gguf::F32); num<quint64>(quint64(n));
        for (int i = 0; i < n; ++i) num<quint32>(0x3f000000);   // 0.5f
    }
};
QByteArray model(const QByteArray &arch, const QByteArray &tmpl, int keysExtra = 0, bool shaped = true, const QByteArray &name = "Tiny Chat 1B Instruct")
{
    Writer w;
    w.b = "GGUF";
    w.num<quint32>(3);
    w.num<quint64>(0);                // tensors
    w.num<quint64>(quint64(7 + keysExtra + (shaped ? 2 : 0)));
    w.kvString("general.architecture", arch);
    w.kvString("general.name", name);
    w.kvString("general.size_label", "1B");
    w.kvStrings("tokenizer.ggml.tokens", {"<s>", "</s>", "hello", "world"});
    w.kvFloats("tokenizer.ggml.scores", 4);
    w.kvU32(arch + ".context_length", 32768);
    if (shaped) {
        w.kvU32(arch + ".embedding_length", 2048);
        w.kvU32(arch + ".block_count", 16);
    }
    w.kvString("tokenizer.chat_template", tmpl);
    if (keysExtra) w.kvU32("split.count", 3);
    return w.b;
}
// A model of DeepSeek's kind: its layers (blocks), how many of them guess
// further words (nextn, "MTP"), and the names of its tensors, listed after the keys
QByteArray withTensors(quint32 blocks, quint32 nextn, const QList<QByteArray> &tensors, const QByteArray &name = "DeepSeek V4 Flash")
{
    const QByteArray arch = "deepseek4";
    Writer w;
    w.b = "GGUF";
    w.num<quint32>(3);
    w.num<quint64>(quint64(tensors.size()));
    w.num<quint64>(8);
    w.kvString("general.architecture", arch);
    w.kvString("general.name", name);
    w.kvStrings("tokenizer.ggml.tokens", {"<s>", "</s>"});
    w.kvU32(arch + ".context_length", 65536);
    w.kvU32(arch + ".embedding_length", 4096);
    w.kvU32(arch + ".block_count", blocks);
    w.kvU32(arch + ".nextn_predict_layers", nextn);
    w.kvString("tokenizer.chat_template", "{{ messages }}");
    for (const QByteArray &t : tensors) {
        w.str(t);
        w.num<quint32>(2);              // dimensions
        w.num<quint64>(4096);
        w.num<quint64>(4096);
        w.num<quint32>(8);              // Q8_0
        w.num<quint64>(0);              // where its data is
    }
    return w.b;
}
// The DeepSeek V4 Flash MTP head as its real header has it (read on 26 Dec
// 2026 from huihui-ai's page, DeepSeek-V4-Flash-MTP-Q4K-Q8_0-F32.gguf): its
// own kind, five keys, the counts under deepseek4.*, only mtp.0.* tensors
QByteArray deepseekHead(const QByteArray &arch = "deepseek4_mtp_support")
{
    Writer w;
    w.b = "GGUF";
    w.num<quint32>(3);
    w.num<quint64>(2);
    w.num<quint64>(5);
    w.kvString("general.architecture", arch);
    w.kvString("general.name", "DeepSeek V4 Flash MTP support");
    w.kvU32("deepseek4.nextn_predict_layers", 1);
    w.kvU32("deepseek4.mtp_layer_count", 1);
    w.kvU32("deepseek4.expert_count", 256);
    for (const QByteArray &t : {QByteArrayLiteral("mtp.0.hc_head_base.weight"), QByteArrayLiteral("mtp.0.hc_attn_fn.weight")}) {
        w.str(t);
        w.num<quint32>(1);
        w.num<quint64>(4096);
        w.num<quint32>(0);
        w.num<quint64>(0);
    }
    return w.b;
}
// A file of a Hugging Face page's answer (its "siblings")
QJsonObject sibling(const QString &path, double bytes, const QString &sha = QString(64, u'a'))
{
    return {{"rfilename", path}, {"lfs", QJsonObject{{"size", bytes}, {"sha256", sha}}}};
}
gguf::Info readOf(const QByteArray &data)
{
    QBuffer buf;
    buf.setData(data);
    buf.open(QIODevice::ReadOnly);
    return gguf::read(buf, data.size());
}
} // namespace

class AiTests : public QObject
{
    Q_OBJECT
private slots:
    // How much memory the AI may use: Automatic is the rule before 0.9.11, so
    // nothing changes until someone moves the slider (board AIMemory)
    void automaticIsHalfAndOneGB()
    {
        QCOMPARE(memshare::shareGB(15.5, 0), 8.75);     // a 16 GB computer
        QCOMPARE(memshare::shareGB(7.7, 0), 4.85);      // 8 GB
        QCOMPARE(memshare::shareGB(31.3, 0), 16.65);    // 32 GB
        QCOMPARE(memshare::shareGB(15.5, -3), 8.75);    // nonsense is Automatic
    }
    void slidersEndsAndAmber()
    {
        // 1 GB up to all but 2.5 GB, in 0.5 GB steps
        QCOMPARE(memshare::mostGB(15.5), 13.0);
        QCOMPARE(memshare::mostGB(31.3), 28.5);
        QCOMPARE(memshare::mostGB(7.7), 5.0);
        // never less than Automatic: a small computer keeps what it has today
        QCOMPARE(memshare::mostGB(5.7), memshare::autoGB(5.7));
        QCOMPARE(memshare::mostGB(3.8), memshare::autoGB(3.8));
        // amber (an administrator's password) past three quarters
        QCOMPARE(memshare::warnGB(15.5), 11.625);
        QVERIFY(!memshare::needsAdmin(11.5, 15.5));
        QVERIFY(memshare::needsAdmin(12, 15.5));
        QVERIFY(!memshare::needsAdmin(0, 15.5));        // Automatic never asks
        QVERIFY(!memshare::needsAdmin(memshare::autoGB(5.7), 5.7));
    }
    void chosenAmountsAreTidied()
    {
        QCOMPARE(memshare::tidy(9.2, 15.5), 9.0);
        QCOMPARE(memshare::tidy(9.3, 15.5), 9.5);
        QCOMPARE(memshare::tidy(0.2, 15.5), 1.0);       // at least 1 GB
        QCOMPARE(memshare::tidy(40, 15.5), 13.0);       // at most all but 2.5 GB
        QCOMPARE(memshare::tidy(0, 15.5), 0.0);
        QCOMPARE(memshare::shareGB(15.5, 12.5), 12.5);
        // the memory went (a stick taken out): what was chosen shrinks with it
        QCOMPARE(memshare::shareGB(7.7, 12.5), 5.0);
    }
    void ceilingNeverPastTheChoice()
    {
        // Automatic: the model's need and 1.5 GB for 8,192 pieces, as before
        memshare::Limits l = memshare::limits(6, 8192, 15.5, 0);
        QCOMPARE(l.ceilingGB, 7.5);
        QCOMPARE(l.ctx, 8192);
        // plenty given: the same
        l = memshare::limits(6, 8192, 15.5, 11);
        QCOMPARE(l.ceilingGB, 7.5);
        QCOMPARE(l.ctx, 8192);
        // tight: a shorter context, and the ceiling is the choice
        l = memshare::limits(6, 8192, 15.5, 7);
        QCOMPARE(l.ctx, 5120);
        QVERIFY(l.ceilingGB <= 7.0);
        // tighter still: never under 4,096 pieces, never past the choice
        l = memshare::limits(6, 8192, 15.5, 6);
        QCOMPARE(l.ctx, 4096);
        QCOMPARE(l.ceilingGB, 6.0);
        // a model with a short context of its own keeps it
        l = memshare::limits(3, 4096, 15.5, 3.5);
        QCOMPARE(l.ctx, 4096);
        QCOMPARE(l.ceilingGB, 3.5);
        // never more than the computer has less 1 GB
        l = memshare::limits(13, 8192, 15.5, 0);
        QCOMPARE(l.ceilingGB, 14.5);
    }
    void wishesSayWhatWasChosen()
    {
        const QJsonObject req{{"about", "I garden in Leeds."}, {"style", "own"}, {"ownStyle", "Short, with lists."},
                              {"project", QJsonObject{{"name", "Garden"}, {"instructions", "Keep it practical."}}}, {"sheet", true}};
        const QString t = aiwishes::text(req);
        QVERIFY(t.contains(QStringLiteral("I garden in Leeds.")));
        QVERIFY(t.contains(QStringLiteral("Short, with lists.")));
        QVERIFY(t.contains(QStringLiteral("Garden")));
        QVERIFY(t.contains(QStringLiteral("Keep it practical.")));
        QVERIFY(t.contains(QStringLiteral("<doc title=")));
        QVERIFY(aiwishes::text(QJsonObject{}).isEmpty());
        QVERIFY(aiwishes::text(QJsonObject{{"sheet", true}}).contains(QStringLiteral("</doc>")));
    }
    void wishesAreKeptShort()
    {
        const QString t = aiwishes::text(QJsonObject{{"about", QString(5000, u'x')}});
        QVERIFY(t.size() < 1400);
    }
    void titlesAreTidied()
    {
        QCOMPARE(aiwishes::tidyTitle(QStringLiteral("Title: \"Camping by the sea\".")), QStringLiteral("Camping by the sea"));
        QCOMPARE(aiwishes::tidyTitle(QStringLiteral("<think>hmm</think>\nGarden plan for spring\nmore")), QStringLiteral("Garden plan for spring"));
        QVERIFY(aiwishes::tidyTitle(QString(200, u'a') + QStringLiteral(" b")).size() <= 60);
        QCOMPARE(aiwishes::tidyTitle(QStringLiteral("cover letter for a library job")), QStringLiteral("Cover letter for a library job"));
    }

    void readsAChatModel()
    {
        const gguf::Info i = readOf(model("qwen3", "{% if enable_thinking %}<think>{% endif %}{{ messages }}"));
        QVERIFY2(i.ok, qPrintable(i.why));
        QCOMPARE(i.arch, QStringLiteral("qwen3"));
        QCOMPARE(i.name, QStringLiteral("Tiny Chat 1B Instruct"));
        QCOMPARE(i.sizeLabel, QStringLiteral("1B"));
        QCOMPARE(i.ctx, qint64(32768));
        QVERIFY(gguf::refusal(i).isEmpty());
        QVERIFY(gguf::switchableThinking(i));
        QVERIFY(!gguf::alwaysReasons(i));
    }
    void reasoningModels()
    {
        const gguf::Info i = readOf(model("gpt-oss", "<|start|>assistant<|channel|>analysis"));
        QVERIFY(i.ok);
        QVERIFY(gguf::alwaysReasons(i));
    }
    void refusesWhatCantChat()
    {
        QVERIFY(!gguf::refusal(readOf(model("llama", ""))).isEmpty());          // no chat format
        QVERIFY(!gguf::refusal(readOf(model("clip", "x"))).isEmpty());          // a picture-reading part
        QVERIFY(!gguf::refusal(readOf(model("bert", "x"))).isEmpty());          // for searching
        QVERIFY(!gguf::refusal(readOf(model("llama", "x", 1))).isEmpty());      // in three files
        QVERIFY(!gguf::refusal(readOf(model("llama", "x", 0, false))).isEmpty()); // no size or layers: llama.cpp can't load it
        QVERIFY(!gguf::refusal(readOf(QByteArray("PK\x03\x04 not a model"))).isEmpty());
    }
    void refusesHelpers()
    {
        // By what the file is (0.9.10): the kinds llama.cpp runs only beside
        // their model, whatever the file is called. The real Muse Glimmer
        // DFlash2 helper says dflash (26 Dec 2026), with a chat format and shape
        for (const QByteArray &kind : {QByteArrayLiteral("dflash"), QByteArrayLiteral("eagle3"), QByteArrayLiteral("gemma4-assistant")}) {
            const gguf::Info h = readOf(model(kind, "x", 0, true, "Muse Glimmer 1.5 30B"));
            QVERIFY(h.ok);
            QCOMPARE(gguf::refusal(h), gguf::kHelper);
            QVERIFY(gguf::isHelper(h));
        }
        QVERIFY(gguf::helperArch(QStringLiteral("deepseek4_mtp_support")));
        QVERIFY(gguf::helperArch(QStringLiteral("glm4-nextn")));
        for (const char *whole : {"llama", "qwen35", "qwen35moe", "deepseek4", "gemma4", "muse-glimmer", "smtp", "nextnote", "eagle"})
            QVERIFY2(!gguf::helperArch(QString::fromLatin1(whole)), whole);
        // A name no longer decides: a whole model named after its MTP layers
        // (DavidAU's "…-MTP-GGUF" pages) or a drafter's word is added
        const gguf::Info named = readOf(model("qwen35", "x", 0, true, "Qwen3.8 27B NEO CODER MAX MTP"));
        QVERIFY(gguf::refusal(named).isEmpty());
        QVERIFY(gguf::refusal(readOf(model("muse-glimmer", "x", 0, true, "Muse Glimmer 1.5 30B DFlash2 drafter"))).isEmpty());
        // The real DeepSeek V4 Flash head: its own kind, and only MTP layers
        const gguf::Info head = readOf(deepseekHead());
        QVERIFY(head.ok);
        QCOMPARE(head.nextn, qint64(1));
        QVERIFY(head.mtpOnly);
        QCOMPARE(gguf::refusal(head), gguf::kHelper);
        // ... also if it gave its model's kind: no blk.0, only its MTP layer
        QVERIFY(readOf(deepseekHead("deepseek4")).mtpOnly);
        QCOMPARE(gguf::refusal(readOf(deepseekHead("deepseek4"))), gguf::kHelper);
        // The names, for a page's files before any is downloaded (hfpage.h)
        QVERIFY(gguf::helperName(QStringLiteral("dflash-Muse-Glimmer-1.5-30B-INT4-Q4_K.gguf")));
        QVERIFY(gguf::helperName(QStringLiteral("Qwen3-8B-draft-Q4_K_M.gguf")));
        QVERIFY(!gguf::helperName(QStringLiteral("Muse-Glimmer-1.5-30B-INT4-Q4_K.gguf")));
        QVERIFY(!gguf::helperName(QStringLiteral("Draftsman 7B Instruct")));
        QVERIFY(!gguf::helperName(QStringLiteral("Tiny Chat 1B Instruct")));
        // Multi-token prediction and EAGLE heads (0.9.9: DeepSeek V4 Flash's page)
        QVERIFY(gguf::helperName(QStringLiteral("DeepSeek-V4-Flash-MTP-Q4K-Q8_0-F32.gguf")));
        QVERIFY(gguf::helperName(QStringLiteral("Llama-3.1-8B-Instruct-EAGLE3-Q4_K_M.gguf")));
        QVERIFY(gguf::helperName(QStringLiteral("Qwen3-8B_eagle3.gguf")));
        QVERIFY(gguf::helperName(QStringLiteral("GLM-4.5-Air-NextN-Q8_0.gguf")));
        QVERIFY(gguf::helperName(QStringLiteral("mtp1-Example-30B.gguf")));
        QVERIFY(!gguf::helperName(QStringLiteral("Smtp-Helper-7B-Instruct")));
        QVERIFY(!gguf::helperName(QStringLiteral("Eagle-7B-Chat")));
        QVERIFY(!gguf::helperName(QStringLiteral("Eagle7B-Chat-Q4_K_M.gguf")));
        QVERIFY(!gguf::helperName(QStringLiteral("Huihui-DeepSeek-V4-Flash-BF16-abliterated-ds4-Q2_K.gguf")));
        QVERIFY(!gguf::helperName(QStringLiteral("Nextnote-3B-Instruct")));
    }
    void helperStoppedEarly()
    {
        // The download's look (AiService::readDownload): the start of the
        // file, as much as has come. A header whose keys are all here decides
        const QByteArray h = model("dflash", "x", 0, true, "Qwen3.8 27B");
        for (int n = 4; n < h.size(); n += 5) {
            QBuffer buf;
            buf.setData(h);
            buf.open(QIODevice::ReadOnly);
            const gguf::Info i = gguf::read(buf, n);     // only n bytes here so far
            QVERIFY2(!i.ok && !gguf::isHelper(i), qPrintable(QString::number(n)));
        }
        QBuffer whole;
        whole.setData(h + QByteArray(4096, '\0'));          // the header and the start of its weights
        whole.open(QIODevice::ReadOnly);
        QVERIFY(gguf::isHelper(gguf::read(whole, h.size())));
        // The head's tensor list cut: nothing decided from its layers, its kind still tells
        const QByteArray d = deepseekHead("deepseek4");
        const gguf::Info cut = readOf(d.left(d.size() - 10));
        QVERIFY(cut.ok);
        QVERIFY(!cut.mtpOnly);
        QVERIFY(gguf::isHelper(readOf(deepseekHead().left(deepseekHead().size() - 10))));
    }
    void refusesHelpersByTheirLayers()
    {
        // The model itself: its first layer, its own and the MTP layer at the end
        const gguf::Info whole = readOf(withTensors(44, 1, {"token_embd.weight", "blk.0.attn_norm.weight", "blk.0.ffn_down.weight",
                                                            "blk.43.nextn.eh_proj.weight", "output.weight"}));
        QVERIFY2(whole.ok, qPrintable(whole.why));
        QCOMPARE(whole.blocks, qint64(44));
        QCOMPARE(whole.nextn, qint64(1));
        QVERIFY(!whole.mtpOnly);
        QVERIFY(gguf::refusal(whole).isEmpty());
        // The MTP layer alone (llama.cpp: no blk.0, so no model of its own)
        const QByteArray head = withTensors(44, 1, {"blk.43.attn_norm.weight", "blk.43.nextn.eh_proj.weight", "blk.43.nextn.enorm.weight"});
        const gguf::Info h = readOf(head);
        QVERIFY(h.ok);
        QVERIFY(h.mtpOnly);
        QCOMPARE(gguf::refusal(h), gguf::kHelper);
        // ... or every layer it has is one
        QCOMPARE(gguf::refusal(readOf(withTensors(1, 1, {"blk.0.nextn.eh_proj.weight"}))), gguf::kHelper);
        // blk.10 isn't blk.0; the first layer found last still counts
        QVERIFY(readOf(withTensors(12, 1, {"blk.10.attn_norm.weight", "blk.11.nextn.eh_proj.weight"})).mtpOnly);
        QVERIFY(!readOf(withTensors(12, 1, {"blk.11.nextn.eh_proj.weight", "blk.10.attn_norm.weight", "blk.0.attn_norm.weight"})).mtpOnly);
        // No MTP layers at all: the tensors aren't looked at
        QVERIFY(!readOf(withTensors(16, 0, {"blk.5.attn_norm.weight"})).mtpOnly);
        QVERIFY(!readOf(model("qwen3", "x")).mtpOnly);
        // A list that can't be read decides nothing (the keys are whole)
        for (int cut = 1; cut < 60; cut += 3) {
            const gguf::Info c = readOf(head.left(head.size() - cut));
            QVERIFY(c.ok);
            QVERIFY2(!c.mtpOnly, qPrintable(QString::number(cut)));
        }
        QByteArray liar = head;
        const int at = liar.indexOf("blk.43.attn_norm.weight") - 8;
        qToLittleEndian<quint64>(quint64(1) << 40, liar.data() + at);
        QVERIFY(!readOf(liar).mtpOnly);
    }
    void pageMarksHelpersAndSaysWhenNothingFits()
    {
        // DeepSeek V4 Flash's page as Hugging Face listed it on 26 Dec 2026
        const QJsonObject page{{"siblings", QJsonArray{
            QJsonObject{{"rfilename", ".gitattributes"}, {"size", 1964}},
            sibling(QStringLiteral("DeepSeek-V4-Flash-MTP-Q4K-Q8_0-F32.gguf"), 3807602400.0),
            sibling(QStringLiteral("Huihui-DeepSeek-V4-Flash-BF16-abliterated-ds4-Q2.gguf"), 86720111200.0),
            sibling(QStringLiteral("Huihui-DeepSeek-V4-Flash-BF16-abliterated-ds4-Q2_K.gguf"), 99705676384.0),
            sibling(QStringLiteral("Huihui-DeepSeek-V4-Flash-BF16-abliterated-ds4-Q4_K.gguf"), 164633502304.0),
            QJsonObject{{"rfilename", "README.md"}, {"size", 8211}}}}};
        // A computer with 31 GB gives a model 16.5 GB at most (AiService::fits)
        const hf::Files small = hf::pageFiles(page, [](double need) { return need <= 31.0 / 2 + 1; });
        QCOMPARE(small.files.size(), 4);
        const QJsonObject mtp = small.files.at(0).toObject();
        QCOMPARE(mtp.value(QLatin1String("whyKey")).toString(), QStringLiteral("helper"));
        QVERIFY(mtp.value(QLatin1String("fits")).toBool());     // it fit: what was taken for a model
        for (const QJsonValue &v : small.kept) QVERIFY(!v.toObject().value(QLatin1String("path")).toString().contains(QLatin1String("MTP")));
        QCOMPARE(small.kept.size(), 3);
        QVERIFY(small.tooBig);
        QCOMPARE(small.needLeast, 90.0);
        QCOMPARE(small.needMost, 170.0);
        // Where one of them fits, nothing is said
        QVERIFY(!hf::pageFiles(page, [](double need) { return need <= 256.0 / 2 + 1; }).tooBig);
        // Only helpers and notes: not "too big" (there's no model to need memory)
        const QJsonObject helpers{{"siblings", QJsonArray{sibling(QStringLiteral("dflash-Muse-Glimmer-1.5-30B-INT4-Q4_K.gguf"), 9e8),
                                                          sibling(QStringLiteral("Muse-Glimmer-1.5-30B.imatrix.gguf"), 5e6)}}};
        QVERIFY(!hf::pageFiles(helpers, [](double) { return false; }).tooBig);
        // Pages where the names don't tell the files apart: the kind Hugging
        // Face read decides (0.9.10, pages as listed on 26 Dec 2026)
        auto keptOf = [](const QJsonObject &page) { return hf::pageFiles(page, [](double) { return true; }).kept.size(); };
        const QJsonObject dflashPage{{"gguf", QJsonObject{{"architecture", "dflash"}}}, {"siblings", QJsonArray{
            sibling(QStringLiteral("Qwen3.8-27B-DFlash2-Q4_K_M.gguf"), 1.1e9), sibling(QStringLiteral("Qwen3.8-27B-DFlash2-Q8_0.gguf"), 2.0e9)}}};
        QCOMPARE(keptOf(dflashPage), 0);
        const QJsonObject dspark{{"gguf", QJsonObject{{"architecture", "dflash"}}}, {"siblings", QJsonArray{
            sibling(QStringLiteral("dspark-DeepSeek-V4.1-Flash-1214-Uncensored-MXFP4.gguf"), 2e9)}}};
        QCOMPARE(keptOf(dspark), 0);
        QCOMPARE(hf::pageFiles(dspark, [](double) { return true; }).files.at(0).toObject().value(QLatin1String("whyKey")).toString(), QStringLiteral("helper"));
        const QJsonObject assistant{{"gguf", QJsonObject{{"architecture", "gemma4-assistant"}}}, {"siblings", QJsonArray{
            sibling(QStringLiteral("gemma-4-26B-A4B-it-assistant-Q8_0.gguf"), 4e8)}}};
        QCOMPARE(keptOf(assistant), 0);
        // Every file says MTP and the page is a whole model's: all can be added
        const QJsonObject mtpModel{{"gguf", QJsonObject{{"architecture", "qwen35"}}}, {"siblings", QJsonArray{
            sibling(QStringLiteral("Qwen3.8-27B-TBrill-NEO-CODER-MAX-MTP-IQ4_XS.gguf"), 15e9),
            sibling(QStringLiteral("Qwen3.8-27B-TBrill-NEO-CODER-MAX-MTP-Q4_K_M.gguf"), 16.5e9),
            sibling(QStringLiteral("mmproj-Qwen3.8-27B-F16.gguf"), 9e8)}}};
        QCOMPARE(keptOf(mtpModel), 2);
        // ... and where only some carry the word, the names decide, whatever the page's kind
        QJsonObject deepseek = page;
        deepseek.insert(QStringLiteral("gguf"), QJsonObject{{"architecture", "deepseek4"}});
        QCOMPARE(keptOf(deepseek), 3);
        const QJsonObject mixed{{"gguf", QJsonObject{{"architecture", "dflash"}}}, {"siblings", QJsonArray{
            sibling(QStringLiteral("Qwen3.8-27B-DFlash2-Q2K_L.gguf"), 9e8), sibling(QStringLiteral("Qwen3.8-27B-Q3Kmix-v1k-noMTP.gguf"), 13e9)}}};
        const hf::Files m = hf::pageFiles(mixed, [](double) { return true; });
        QCOMPARE(m.kept.size(), 1);
        QCOMPARE(m.kept.at(0).toObject().value(QLatin1String("path")).toString(), QStringLiteral("Qwen3.8-27B-Q3Kmix-v1k-noMTP.gguf"));
        // A model in parts: one row, with all its parts' size
        const QJsonObject parts{{"siblings", QJsonArray{sibling(QStringLiteral("Q8_0/Big-Q8_0-00001-of-00002.gguf"), 40e9),
                                                        sibling(QStringLiteral("Q8_0/Big-Q8_0-00002-of-00002.gguf"), 30e9)}}};
        const hf::Files p = hf::pageFiles(parts, [](double need) { return need <= 9; });
        QCOMPARE(p.files.size(), 1);
        QCOMPARE(qint64(p.files.at(0).toObject().value(QLatin1String("bytes")).toDouble()), qint64(70e9));
        QCOMPARE(p.files.at(0).toObject().value(QLatin1String("whyKey")).toString(), QStringLiteral("parts"));
        QVERIFY(p.tooBig);
        QCOMPARE(p.needLeast, gguf::needGB(qint64(70e9)));
    }
    void refusesDamagedFiles()
    {
        const QByteArray whole = model("llama", "{{ messages }}");
        // Cut short anywhere: refused, never read past the end
        for (int n = 4; n < whole.size(); n += 7) QVERIFY2(!readOf(whole.left(n)).ok, qPrintable(QString::number(n)));
        // A string that says it's longer than the file
        QByteArray liar = whole;
        const int at = liar.indexOf("general.name") + int(strlen("general.name")) + 4;
        qToLittleEndian<quint64>(quint64(1) << 40, liar.data() + at);
        QVERIFY(!readOf(liar).ok);
        // An array of floats longer than the file
        QByteArray many = whole;
        const int arr = many.indexOf("tokenizer.ggml.scores") + int(strlen("tokenizer.ggml.scores")) + 4 + 4;
        qToLittleEndian<quint64>(quint64(1) << 33, many.data() + arr);
        QVERIFY(!readOf(many).ok);
        // A version Zirah doesn't know
        QByteArray v9 = whole;
        qToLittleEndian<quint32>(9, v9.data() + 4);
        QVERIFY(!readOf(v9).ok);
    }
    void memory()
    {
        QCOMPARE(gguf::needGB(qint64(1942564512)), 3.0);          // Granite 4.0 Micro, as Zirah's list has it
        QVERIFY(gguf::needGB(qint64(12) << 30) >= 13);
        QCOMPARE(gguf::memoryFor(3), 4);
        QCOMPARE(gguf::memoryFor(6), 12);
        QCOMPARE(gguf::memoryFor(13), 24);
    }
    // llama-server's own words, sorted (29 Dec 2026: Muse Glimmer 1.5 failed every
    // question on the Acer's graphics chip with the catch-all words)
    void sortsTheEnginesWords()
    {
        using aitrouble::Trouble;
        QCOMPARE(aitrouble::of(QStringLiteral("the request exceeds the available context size, try increasing it")), Trouble::TooLong);
        QCOMPARE(aitrouble::of(QStringLiteral("Context size has been exceeded.")), Trouble::TooLong);
        QCOMPARE(aitrouble::of(QStringLiteral("Failed to parse input at pos 112: <|channel|>")), Trouble::Garbled);
        QCOMPARE(aitrouble::of(QStringLiteral("Compute error.")), Trouble::Compute);
        QCOMPARE(aitrouble::of(QStringLiteral("Invalid input batch.")), Trouble::Compute);
        QCOMPARE(aitrouble::of(QStringLiteral("got exception: vk::Queue::submit: ErrorDeviceLost")), Trouble::Compute);
        QCOMPARE(aitrouble::of(QStringLiteral("got exception: vk::Device::allocateMemory: ErrorOutOfDeviceMemory")), Trouble::Compute);
        QCOMPARE(aitrouble::of(QStringLiteral("The engine stopped answering.")), Trouble::Other);
        QCOMPARE(aitrouble::of(QStringLiteral("got exception: Invalid diff: now finding less tool calls!")), Trouble::Other);
        QCOMPARE(aitrouble::of(QString()), Trouble::Other);
    }
    void sameModelFailingAgainAndAgain()
    {
        aitrouble::FailRun run;
        QCOMPARE(run.add(QStringLiteral("muse")), 1);
        QVERIFY(run.count < aitrouble::kFailsToSay);       // the first: "Ask again in a moment"
        QCOMPARE(run.add(QStringLiteral("muse")), aitrouble::kFailsToSay);
        QCOMPARE(run.add(QStringLiteral("muse")), 3);
        // Another model starts a run of its own
        QCOMPARE(run.add(QStringLiteral("gpt-oss")), 1);
        // An answer that comes through ends it
        run.add(QStringLiteral("gpt-oss"));
        run.clear();
        QCOMPARE(run.add(QStringLiteral("gpt-oss")), 1);
        const QString said = aitrouble::keepsFailing(QStringLiteral("Muse Glimmer 1.5 30B INT4 (Q4_K)"));
        QVERIFY(said.contains(QLatin1String("Muse Glimmer 1.5 30B INT4 (Q4_K)")));
        QVERIFY(said.contains(QLatin1String("Models menu")));
        QVERIFY(!said.contains(QLatin1String("Ask again")));
        QVERIFY(aitrouble::keepsFailing(QStringLiteral("  ")).contains(QLatin1String("with this model")));
    }
    // How fast a model is here (pace.h), with the Acer's numbers (29 Dec 2026:
    // Muse Glimmer 30B on an i7-9750H read 6.28 then 5.70 pieces a second)
    void paceOfReading()
    {
        // From a progress report: only what was read for this question counts
        QCOMPARE(aipace::readSpeed(0, 0, 0), 0.0);               // the first report, at the start
        QCOMPARE(aipace::readSpeed(60, 0, 10000), 0.0);          // too little to tell
        QCOMPARE(aipace::readSpeed(512, 0, 400), 0.0);           // too short a time
        QVERIFY(qAbs(aipace::readSpeed(512, 0, 89800) - 5.70) < 0.01);
        QVERIFY(qAbs(aipace::readSpeed(1536, 1024, 89800) - 5.70) < 0.01);   // 1,024 kept from the last question
        // How long it may stay quiet while reading: four batches at the pace
        // seen; it never was the two minutes between words (the Acer's answer
        // was cut off there, one batch of 2,048 taking six minutes)
        QCOMPARE(aipace::readingLimitMs(0), 10 * 60 * 1000);
        QVERIFY(aipace::readingLimitMs(5.70) > 4 * aipace::kBatch / 5.70 * 1000 - 1);
        QVERIFY(aipace::readingLimitMs(5.70) > 2 * 60 * 1000);
        QCOMPARE(aipace::readingLimitMs(2000), 2 * 60 * 1000);    // a graphics card: still two minutes at the least
        QCOMPARE(aipace::readingLimitMs(0.1), 30 * 60 * 1000);    // half an hour at the most
        QCOMPARE(aipace::piecesOf(0), 0);
        QCOMPARE(aipace::piecesOf(3500), 1000);
    }
    void slowModelHere()
    {
        const QJsonObject speeds{{"muse|cpu", QJsonObject{{"read", 5.7}, {"write", 1.9}}},
                                 {"qwen|gpu", QJsonObject{{"read", 900.0}, {"write", 45.0}}}};
        const aipace::Speed muse = aipace::speedOf(speeds, aipace::key(QStringLiteral("muse"), false));
        QVERIFY(muse.known());
        QCOMPARE(muse.read, 5.7);
        QVERIFY(!aipace::speedOf(speeds, aipace::key(QStringLiteral("muse"), true)).known());   // on the chip: not measured
        const aipace::Speed qwen = aipace::speedOf(speeds, aipace::key(QStringLiteral("qwen"), true));
        // A 1,500-piece question and a usual answer: over six minutes for Muse here, seconds for Qwen on the chip
        const double museSecs = aipace::secsFor(muse, 1500, aipace::kAnswerPieces);
        QVERIFY(museSecs > 6 * 60);
        QVERIFY(aipace::secsFor(qwen, 1500, aipace::kAnswerPieces) < 10);
        QCOMPARE(aipace::secsFor(aipace::Speed{}, 1500, 300), 0.0);        // not known: nothing said
        // Writing not measured yet: a third of the reading pace
        QCOMPARE(aipace::secsFor(aipace::Speed{6, 0}, 600, 20), 100.0 + 10.0);
        // What the person is told: the minutes still to come, once the whole wait passes 90 s
        QCOMPARE(aipace::slowMinutes(0, museSecs), int(std::ceil(museSecs / 60)));
        QCOMPARE(aipace::slowMinutes(0, 60), 0);
        QCOMPARE(aipace::slowMinutes(80, 20), 1);
        QCOMPARE(aipace::slowMinutes(300, 0), 0);           // nothing still to come
        // Choosing what to do first: left out when it would take long here
        QVERIFY(aipace::tooSlowToChoose(muse, 800));
        QVERIFY(!aipace::tooSlowToChoose(qwen, 800));
        QVERIFY(!aipace::tooSlowToChoose(aipace::Speed{}, 800));   // not known yet: it chooses (and two minutes cut it short)
    }
};

QTEST_GUILESS_MAIN(AiTests)
#include "tst_ai.moc"
