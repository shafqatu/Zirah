// The AI service's pure parts: the person's wishes for a chat (wishes.h) and
// what an own model's .gguf file says about itself (gguf.h), read from files
// made here, whole, cut short and lying about their lengths
#include "gguf.h"
#include "wishes.h"

#include <QBuffer>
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
