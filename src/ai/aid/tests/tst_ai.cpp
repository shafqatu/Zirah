// The AI service's pure parts: the person's wishes for a chat (wishes.h),
// what an own model's .gguf file says about itself (gguf.h), read from files
// made here, whole, cut short and lying about their lengths, and what a
// Hugging Face page's answer says about its files (hfpage.h)
#include "gguf.h"
#include "hfpage.h"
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
        // A drafter has its model's chat format and shape: only its name tells
        const gguf::Info d = readOf(model("muse-glimmer", "x", 0, true, "Muse Glimmer 1.5 30B DFlash2 drafter"));
        QVERIFY(d.ok);
        QCOMPARE(gguf::refusal(d), gguf::kHelper);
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
        // An MTP head named only "DeepSeek V4 Flash": its header tells
        QCOMPARE(gguf::refusal(readOf(model("deepseek4", "x", 0, true, "DeepSeek V4 Flash MTP"))), gguf::kHelper);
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
};

QTEST_GUILESS_MAIN(AiTests)
#include "tst_ai.moc"
