// SPDX-License-Identifier: GPL-3.0-or-later
#include "meaning.h"
#include "closeness.h"
#include "language.h"
#include "textfold.h"
#include "tongue.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSet>

#include <algorithm>
#include <memory>

namespace zirah::meaning
{
namespace
{
constexpr int kAwaySeconds = 60;
constexpr int kBatchLetters = 1600;      // at once to the engine: a second or two of work
constexpr int kBatchMost = 4;
constexpr int kAskingMs = 5000;          // after a question, before reading goes on
constexpr int kLookAt = 400;             // the closest files looked at for the filters
constexpr int kSimilarMost = 24;

QString kTopics() { return QStringLiteral("meaningTopics"); }
QString kOnce() { return QStringLiteral("meaningOnce"); }       // everything was read once: later files are only news

// What was asked, without the words that are only about asking
QStringList telling(const QStringList &words)
{
    static const QSet<QString> small{"the", "and", "for", "with", "from", "that", "this", "when", "what", "where", "how", "who", "our", "your", "does", "did", "have", "has", "was",
                                     "are", "were", "but", "not", "der", "die", "das", "und", "mit", "ein", "eine", "von", "wann", "wie", "wo", "ist", "unser", "unsere", "mein",
                                     "meine", "les", "des", "une", "pour", "avec", "los", "las", "una", "por", "para", "con", "much", "many", "about", "into", "his", "her"};
    // Urdu, Hindi, Arabic and Persian, written one way like the words they're held against
    static const QSet<QString> smaller = [] {
        QSet<QString> set;
        for (const char *w : {"میں", "اور", "ہیں", "کیا", "کب", "کہاں", "کون", "کیسے", "میرا", "میری", "میرے", "ہمارا", "ہماری", "ہمارے", "نہیں", "والا", "والی", "والے", "تھا", "تھی", "تھے", "گا", "گی", "ہوا", "ہوئی", "اس", "ان",
                              "میرے", "में", "और", "हैं", "कहाँ", "मेरा", "मेरी", "मेरे", "हमारा", "हमारी", "हमारे", "नहीं", "वाला", "वाली", "على", "إلى", "هذا", "هذه", "متى", "أين", "التي", "الذي", "این", "است", "چه", "برای"})
            set.insert(zirah::fold(QString::fromUtf8(w)));
        return set;
    }();
    QStringList out;
    for (const QString &w : words) {
        const QString f = zirah::fold(w);
        // Scripts with short words count from three letters, others from four
        const int least = !f.isEmpty() && f[0].script() == QChar::Script_Latin ? 4 : 3;
        if (f.size() >= least && !small.contains(f) && !smaller.contains(f)) out << w;
    }
    return out;
}

// For a question with a time in it ("the hotel booking from March"): with those words and
// without. A letter often says its month, a photo never does, so whichever is closer counts.
QList<Store::Hit> closer(const QList<Store::Hit> &a, const QList<Store::Hit> &b)
{
    if (b.isEmpty()) return a;
    QHash<qint64, qsizetype> at;
    QList<Store::Hit> all = a;
    for (qsizetype i = 0; i < all.size(); ++i) at.insert(all[i].file, i);
    for (const Store::Hit &h : b) {
        const auto it = at.constFind(h.file);
        if (it == at.cend()) all << h;
        else if (h.close > all[*it].close) all[*it] = h;
    }
    std::stable_sort(all.begin(), all.end(), [](const Store::Hit &x, const Store::Hit &y) { return x.close > y.close; });
    return all;
}

// One line with the closest sentence marked, some words before it
QString snippetOf(const QString &text, const Passage &passage, const Passage &closest)
{
    const int end = qMin(int(text.size()), passage.at + passage.length);
    if (closest.length <= 0) return text.mid(passage.at, 180).simplified();
    int from = closest.at;
    if (closest.at > passage.at) {
        from = qMax(passage.at, closest.at - 36);
        while (from > passage.at && from < closest.at && !text[from - 1].isSpace()) ++from;
    }
    const QString before = text.mid(from, closest.at - from).simplified(), mark = text.mid(closest.at, closest.length).simplified(),
                  after = text.mid(closest.at + closest.length, qMin(120, end - closest.at - closest.length)).simplified();
    return (from > passage.at ? QStringLiteral("… ") : QString()) + (before.isEmpty() ? QString() : before + QLatin1Char(' ')) + QChar(1) + mark + QChar(2)
           + (after.isEmpty() ? QString() : QLatin1Char(' ') + after);
}

Scale scaleFor(bool picture, const QString &asked)
{
    const Scale s = picture ? kPictureScale : kPaperScale;
    return !asked.isEmpty() && knows(asked) < 2 ? s.lessSure(picture ? 0.05f : 0.08f) : s;
}

qint64 takenAt(const QJsonObject &file)
{
    const QDateTime t = QDateTime::fromString(file.value(QLatin1String("meta")).toObject().value(QLatin1String("taken")).toString(), Qt::ISODate);
    return t.isValid() ? t.toSecsSinceEpoch() : qint64(file.value(QLatin1String("mtime")).toDouble());
}
}

Meaning::Meaning(Index *index, Settings *settings, Embedder *embedder, QObject *parent)
    : QObject(parent), m_index(index), m_settings(settings), m_embedder(embedder), m_away(kAwaySeconds)
{
    m_pump.setSingleShot(true);
    connect(&m_pump, &QTimer::timeout, this, &Meaning::pump);
    // Nobody has searched for a while: the numbers leave the memory (they stay in the index)
    m_unload.setSingleShot(true);
    m_unload.setInterval(5 * 60 * 1000);
    connect(&m_unload, &QTimer::timeout, this, [this] { m_store.unload(); });
    connect(&m_away, &Away::changed, this, [this](bool away) {
        // Back at the mouse: reading stops now, and goes on from this file later
        if (!away && m_settings->means(QStringLiteral("away")) && !m_everything && m_work.busy) {
            ++m_generation;
            m_embedder->rest();
            m_queue.prepend(m_work.file);
            m_work = {};
        }
        m_pump.start(away ? 0 : 1000);
        emit changed();
    });
    connect(m_embedder, &Embedder::changed, this, [this] {
        indexOpened();
        m_pump.start(100);
        emit changed();
    });
}

void Meaning::setHost(const std::function<QString()> &why, const std::function<bool()> &onBattery)
{
    m_hostWhy = why;
    m_onBattery = onBattery;
}

void Meaning::indexOpened()
{
    if (!on() || !m_index->isOpen()) {
        m_store.close();
        return;
    }
    // (the model's name is in zirah-aid's list; until it answers, nothing is thrown away)
    if (m_embedder->version().isEmpty() || m_store.isOpen()) return;
    m_store.open(m_index->db(), m_embedder->version());
    m_countsAt = 0;
}

void Meaning::indexCloses()
{
    ++m_generation;
    if (m_work.busy) m_embedder->rest();
    m_work = {};
    m_queue.clear();
    m_store.close();
}

void Meaning::hostChanged()
{
    if (!on()) return;
    if (m_work.busy && !waitReason().isEmpty()) {
        ++m_generation;
        m_embedder->rest();
        m_queue.prepend(m_work.file);
        m_work = {};
    }
    m_pump.start(500);
}

bool Meaning::hasRead(const QString &path)
{
    if (!m_store.isOpen() || !m_index->isOpen()) return false;
    const qint64 id = m_index->idOf(path);
    const QJsonObject f = id ? m_index->file(id) : QJsonObject();
    return f.value(QLatin1String("group")).toString() == QLatin1String("photo") ? !f.value(QLatin1String("thumb")).toString().isEmpty() : id && !m_store.partsOf(id).isEmpty();
}

void Meaning::settingsChanged()
{
    ++m_generation;
    m_queue.clear();
    if (m_work.busy) m_embedder->rest();
    m_work = {};
    if (!on()) {
        // Off: it forgets everything, at once
        m_away.watch(false);
        m_everything = false;
        m_asked.clear();
        m_askedOrder.clear();
        m_space = {};
        m_store.close();
        if (m_index->isOpen()) {
            Store::drop(m_index->db());
            m_index->clean();
        }
        m_readFiles = 0;
        m_readingMs = 0;
        m_countsAt = 0;
        emit changed();
        return;
    }
    m_embedder->fetch(pictures());     // (what's here already is passed over)
    indexOpened();
    if (m_store.isOpen() && !pictures()) m_store.forgetPictures();
    m_countsAt = 0;
    m_pump.start(200);
    emit changed();
}

void Meaning::filesChanged()
{
    m_countsAt = 0;
    if (on() && !m_work.busy && !m_pump.isActive()) m_pump.start(1500);
}

void Meaning::readNow()
{
    m_everything = true;
    if (m_settings->means(QStringLiteral("paused"))) m_settings->set(QStringLiteral("meaning.paused"), false);
    m_pump.start(0);
    emit changed();
}

// ---- reading ---------------------------------------------------------------------------------------

QString Meaning::waitReason() const
{
    if (m_stopped) return {};
    if (m_settings->means(QStringLiteral("paused"))) return QObject::tr("Paused");
    if (m_hostWhy) {
        const QString why = m_hostWhy();
        if (!why.isEmpty()) return why;
    }
    if (m_everything) return {};
    if (m_settings->means(QStringLiteral("mains")) && m_onBattery && m_onBattery()) return QObject::tr("Waiting until the computer is charging");
    if (m_settings->means(QStringLiteral("away")) && !m_away.away()) return QObject::tr("Waiting until you’re away from the computer");
    return {};
}

void Meaning::pump()
{
    if (!on() || m_work.busy || !m_index->isOpen() || !m_embedder->have("words")) return;
    indexOpened();
    if (!m_store.isOpen()) return;
    if (m_queue.isEmpty()) m_queue = m_store.waiting(pictures() && m_embedder->have("pictures"), 40);
    if (m_queue.isEmpty()) {
        const bool was = m_everything;
        m_everything = false;
        if (m_index->kv(kOnce()).isEmpty() && m_store.counts(pictures()).read > 0) m_index->setKv(kOnce(), QStringLiteral("1"));
        if (!m_stopped) m_away.watch(false);
        if (was || m_countsAt) {
            m_countsAt = 0;      // (counted again at the next look: all of it is read now)
            emit changed();
        }
        return;
    }
    if (!m_stopped) m_away.watch(m_settings->means(QStringLiteral("away")) && !m_everything);
    if (!waitReason().isEmpty()) {
        m_pump.start(30 * 1000);
        return;
    }
    // Someone is asking just now
    if (!m_stopped && m_lastAsked.isValid() && m_lastAsked.elapsed() < kAskingMs) {
        m_pump.start(int(kAskingMs - m_lastAsked.elapsed()) + 50);
        return;
    }
    // Search's own reading comes first: it gives the words there are to read here
    if (!m_stopped && m_index->pendingCount() > 0) {
        m_pump.start(5000);
        return;
    }
    if (!m_space.ready()) {
        learnTopics();
        return;
    }
    readNext();
}

// What the groups and albums are asked for (topics.h): once for each model, then kept
void Meaning::learnTopics()
{
    if (m_learning) return;
    QCryptographicHash h(QCryptographicHash::Sha256);
    h.addData(m_embedder->version().toUtf8());
    m_learn = {};
    for (const Topic &t : topics())
        for (const QString &p : t.phrases) {
            m_learn.items.append(questionText(p));
            h.addData(p.toUtf8());
        }
    m_learn.key = QString::fromLatin1(h.result().toHex().left(16));
    const QJsonObject kept = QJsonDocument::fromJson(m_index->kv(kTopics()).toUtf8()).object();
    if (kept.value(QLatin1String("key")).toString() == m_learn.key) {
        const QByteArray raw = QByteArray::fromBase64(kept.value(QLatin1String("numbers")).toString().toLatin1());
        if (raw.size() == m_learn.items.size() * kNumbers) {
            for (qsizetype i = 0; i < m_learn.items.size(); ++i) m_learn.numbers.append(unpack(raw.constData() + i * kNumbers));
            learned();
            return;
        }
    }
    m_learning = true;
    learnMore();
}

void Meaning::learnMore()
{
    const qsizetype have = m_learn.numbers.size();
    if (have >= m_learn.items.size()) {
        m_learning = false;
        const bool other = !m_index->kv(kTopics()).isEmpty();
        QByteArray raw;
        for (const Vec &v : std::as_const(m_learn.numbers)) raw += pack(v);
        m_index->setKv(kTopics(), QString::fromUtf8(QJsonDocument(QJsonObject{{"key", m_learn.key}, {"numbers", QString::fromLatin1(raw.toBase64())}}).toJson(QJsonDocument::Compact)));
        learned();
        if (other && m_store.isOpen()) m_store.sortAgain(m_space);
        return;
    }
    QJsonArray some;
    for (qsizetype i = have; i < qMin<qsizetype>(m_learn.items.size(), have + 16); ++i) some.append(m_learn.items.at(i));
    const quint64 generation = m_generation;
    m_embedder->ask(some, false, [this, generation, count = some.size()](const QString &why, const QList<QList<float>> &numbers) {
        if (generation != m_generation) { m_learning = false; m_pump.start(1000); return; }
        bool good = why.isEmpty() && numbers.size() == count;
        for (const QList<float> &n : numbers) {
            Vec v;
            good = good && settle(n.constData(), n.size(), Side::Question, &v);
            if (good) m_learn.numbers.append(v);
        }
        if (good) { learnMore(); return; }
        m_learning = false;
        m_lastTrouble = why;
        m_pump.start(why == QLatin1String("rest") ? 1000 : 60 * 1000);
    });
}

void Meaning::learned()
{
    m_space.phrases.clear();
    qsizetype at = 0;
    for (const Topic &t : topics()) {
        m_space.phrases.append(m_learn.numbers.mid(at, t.phrases.size()));
        at += t.phrases.size();
    }
    m_learn = {};
    m_pump.start(0);
}

void Meaning::readNext()
{
    const Store::Waiting f = m_queue.takeFirst();
    m_work = {};
    m_work.file = f;
    m_work.busy = true;
    m_session.start();
    if (f.words) {
        QList<Work::Bit> all;
        const QList<Store::Part> parts = m_store.partsOf(f.file);
        for (const Store::Part &p : parts)
            for (const Passage &x : passages(p.text)) all.append({p.id, x, p.text.mid(x.at, x.length)});
        for (int i : spread(int(all.size()))) m_work.bits.append(all[i]);
    }
    embedBatch();
}

void Meaning::embedBatch()
{
    const quint64 generation = m_generation;
    const Store::Waiting f = m_work.file;
    QJsonArray items;
    if (m_work.at < m_work.bits.size()) {
        const QString title = f.title.isEmpty() ? f.name.section(QLatin1Char('.'), 0, -2) : f.title;
        int letters = 0;
        for (qsizetype i = m_work.at; i < m_work.bits.size() && items.size() < kBatchMost; ++i) {
            if (!items.isEmpty() && letters + m_work.bits[i].text.size() > kBatchLetters) break;
            letters += int(m_work.bits[i].text.size());
            items.append(paperText(title, m_work.bits[i].text));
        }
        m_embedder->ask(items, false, [this, generation, count = items.size()](const QString &why, const QList<QList<float>> &numbers) {
            if (generation != m_generation) return;
            if (!why.isEmpty()) { letGo(why); return; }
            for (qsizetype i = 0; i < count; ++i) {
                Vec v;
                const Work::Bit &b = m_work.bits[m_work.at + i];
                if (i < numbers.size() && settle(numbers[i].constData(), numbers[i].size(), Side::Paper, &v)) m_work.read.append({b.part, b.place.at, b.place.length, v});
            }
            m_work.at += count;
            embedBatch();
        });
        return;
    }
    if (m_work.file.words) {
        m_work.file.words = false;
        if (m_work.read.isEmpty() && !m_work.bits.isEmpty()) m_store.couldnt(f.file, false);
        else m_store.putWords(f.file, m_work.read, m_space);
    }
    if (f.picture) {
        QFile t(f.thumb);
        const QByteArray jpeg = t.open(QIODevice::ReadOnly) && t.size() < 300 * 1024 ? t.readAll() : QByteArray();
        if (!jpeg.startsWith("\xff\xd8")) {
            m_store.couldnt(f.file, true);
            fileDone();
            return;
        }
        m_embedder->ask(QJsonArray{pictureItem(jpeg)}, false, [this, generation, file = f.file](const QString &why, const QList<QList<float>> &numbers) {
            if (generation != m_generation) return;
            if (!why.isEmpty()) { letGo(why); return; }
            Vec v;
            if (!numbers.isEmpty() && settle(numbers[0].constData(), numbers[0].size(), Side::Picture, &v)) m_store.putPicture(file, v, m_space);
            else m_store.couldnt(file, true);
            fileDone();
        });
        return;
    }
    fileDone();
}

void Meaning::letGo(const QString &why)
{
    const Store::Waiting f = m_work.file;
    m_work = {};
    m_lastTrouble = why;
    if (why == QLatin1String("engine") && ++m_failures >= 3) {
        // The same file took the engine down again and again: passed over
        m_failures = 0;
        if (f.words) m_store.couldnt(f.file, false);
        if (f.picture) m_store.couldnt(f.file, true);
        m_pump.start(1000);
    } else {
        m_queue.prepend(f);
        // No memory to spare, or someone else's session is in front: later
        m_pump.start(why == QLatin1String("rest") ? 1000 : why == QLatin1String("memory") ? 5 * 60 * 1000 : 60 * 1000);
    }
    emit changed();
}

void Meaning::fileDone()
{
    m_readingMs += m_session.elapsed();
    ++m_readFiles;
    m_failures = 0;
    m_lastTrouble.clear();
    m_work = {};
    if (QDateTime::currentSecsSinceEpoch() - m_countsAt > 5) {
        m_countsAt = 0;
        emit changed();
    }
    m_pump.start(0);
}

void Meaning::readAllNow()
{
    m_stopped = true;
    QEventLoop loop;
    for (;;) {
        pump();
        if (!m_work.busy && !m_learning && m_queue.isEmpty() && m_store.waiting(pictures() && m_embedder->have("pictures"), 1).isEmpty()) break;
        loop.processEvents(QEventLoop::AllEvents, 50);
    }
    m_stopped = false;
}

// ---- how it's going ----------------------------------------------------------------------------------

QString Meaning::trouble(const QString &why, bool asked)
{
    if (why.isEmpty() || why == QLatin1String("rest") || why == QLatin1String("busy") || why == QLatin1String("no model")) return {};
    if (asked && why == QLatin1String("memory")) return QObject::tr("There isn’t enough free memory for that just now. Close something big and ask again.");
    if (asked) return QObject::tr("The part that understands words didn’t start. Ask again in a moment.");
    if (why == QLatin1String("memory")) return QObject::tr("Not enough free memory just now. It tries again by itself.");
    if (why == QLatin1String("denied")) return QObject::tr("It reads only while it’s you at the screen.");
    return QObject::tr("The part that understands words didn’t start. It tries again by itself.");
}

QJsonObject Meaning::status()
{
    QJsonObject out{{"on", on()}, {"wantsPictures", m_settings->means(QStringLiteral("pictures"))}, {"mains", m_settings->means(QStringLiteral("mains"))},
                    {"away", m_settings->means(QStringLiteral("away"))}, {"model", m_embedder->status()}};
    if (!on() || !m_store.isOpen()) return out;
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    if (now - m_countsAt > 10) {
        m_counts = m_store.counts(pictures());
        m_countsAt = now;
    }
    const int left = qMax(0, m_counts.files - m_counts.read);
    out["files"] = m_counts.files;
    out["read"] = m_counts.read;
    out["words"] = m_counts.words;
    out["pictures"] = m_counts.pictures;
    out["passages"] = m_counts.passages;
    out["years"] = m_counts.years;
    out["topics"] = m_counts.topics;
    out["bytes"] = double(m_store.bytes());
    out["everything"] = m_everything;
    out["reading"] = m_work.busy;
    out["once"] = m_counts.read > 0 && !m_index->kv(kOnce()).isEmpty();
    if (left > 0) {
        out["waiting"] = waitReason();
        out["trouble"] = trouble(m_lastTrouble);
        if (m_readFiles >= 3) out["leftSeconds"] = double(m_readingMs) / 1000.0 / m_readFiles * left;
    }
    return out;
}

// ---- asking --------------------------------------------------------------------------------------------

void Meaning::vectorsOf(const QString &words, const QString &more, const std::function<void(const QString &, const Vec &, const Vec *)> &then)
{
    vectorOf(words, [this, more, then](const QString &why, const Vec &to) {
        if (!why.isEmpty() || more.isEmpty()) { then(why, to, nullptr); return; }
        // (the second one failing is no reason to find nothing)
        vectorOf(more, [to, then](const QString &why, const Vec &with) { then({}, to, why.isEmpty() ? &with : nullptr); });
    });
}

void Meaning::vectorOf(const QString &words, const std::function<void(const QString &, const Vec &)> &then)
{
    const QString key = zirah::fold(words).simplified();
    if (m_asked.contains(key)) {
        m_askedOrder.removeOne(key);
        m_askedOrder.append(key);
        then({}, m_asked.value(key));
        return;
    }
    m_lastAsked.start();
    m_embedder->ask(QJsonArray{questionText(words)}, true, [this, key, then](const QString &why, const QList<QList<float>> &numbers) {
        Vec v{};
        if (!why.isEmpty()) { then(why, v); return; }
        if (numbers.isEmpty() || !settle(numbers[0].constData(), numbers[0].size(), Side::Question, &v)) { then(QStringLiteral("engine"), v); return; }
        m_asked.insert(key, v);
        m_askedOrder.append(key);
        while (m_askedOrder.size() > 60) m_asked.remove(m_askedOrder.takeFirst());
        then({}, v);
    });
}

QJsonObject Meaning::shown(const Store::Hit &h, int closeness, const Query &q, const When &time)
{
    QJsonObject j = m_index->file(h.file, q);
    if (j.isEmpty()) return j;
    const qint64 at = h.picture ? takenAt(j) : qint64(j.value(QLatin1String("mtime")).toDouble());
    if (time.valid()) {
        const QDate day = QDateTime::fromSecsSinceEpoch(at).date();
        if (day < time.from || day >= time.to) return {};
    }
    const QJsonObject meta = j.value(QLatin1String("meta")).toObject();
    j["closeness"] = closeness;
    j["close"] = double(h.close);
    j["at"] = double(at);
    j["picture"] = h.picture;
    if (meta.contains(QLatin1String("pages"))) j["pages"] = meta.value(QLatin1String("pages"));
    j.remove(QLatin1String("meta"));
    if (!h.picture) {
        int n = 0;
        const QString text = m_store.partText(h.part, &n);
        j["page"] = n + 1;
        j["part"] = double(h.part);
        j["passage"] = QJsonArray{h.at, h.length};
        j["snippet"] = snippetOf(text, {h.at, h.length}, {});
        const QString in = tongue(text.mid(0, 4000));
        if (!in.isEmpty()) j["tongue"] = in;
    }
    return j;
}

void Meaning::find(const Query &q, const QJsonObject &options, const Answer &then)
{
    QJsonObject out{{"query", q.text}};
    if (!on()) { out["state"] = "off"; then(out); return; }
    if (!m_store.isOpen() || !m_embedder->have("words")) { out["state"] = "model"; then(out); return; }
    if (q.words.isEmpty() || !q.name.isEmpty()) { out["state"] = "nothing"; then(out); return; }
    QString words = q.words.join(QLatin1Char(' '));
    const QString all = words;
    When time = options.value(QLatin1String("anyTime")).toBool() ? When() : when(words, QDate::currentDate());
    if (time.valid() && !time.rest.trimmed().isEmpty()) {
        words = time.rest;
        out["time"] = QJsonObject{{"said", time.said}, {"label", time.month ? zirah::language::date(time.from, QStringLiteral("MMMM yyyy")) : time.year ? QString::number(time.from.year()) : time.said}};
    }
    const QString asked = tongue(words);
    out["asked"] = asked;
    out["askedName"] = tongueName(asked);
    if (!asked.isEmpty() && knows(asked) == 0) { out["state"] = "language"; then(out); return; }
    if (!asked.isEmpty() && knows(asked) == 1) out["lessSure"] = true;      // (said beside what it found)
    if (words.size() < 3 && asked != QLatin1String("zh") && asked != QLatin1String("ja") && asked != QLatin1String("ko")) { out["state"] = "nothing"; then(out); return; }
    m_unload.start();
    vectorsOf(words, words == all ? QString() : all, [this, out, q, time, options, asked, then](const QString &why, const Vec &to, const Vec *with) mutable {
        if (!why.isEmpty()) {
            out["state"] = "trouble";
            out["trouble"] = trouble(why, true);
            then(out);
            return;
        }
        if (!m_store.isOpen()) { out["state"] = "off"; then(out); return; }
        const int limit = qBound(1, options.value(QLatin1String("limit")).toInt(6), 200);
        // Files asks for what's inside the folder it shows, Pictures for pictures only
        const QString folder = options.value(QLatin1String("folder")).toString();
        const QString kind = options.value(QLatin1String("only")).toString();
        // What the exact words find is shown by itself, below: not twice
        QSet<QString> exact;
        if (!options.value(QLatin1String("withExact")).toBool()) {
            Query whole = q;
            const QJsonObject e = m_index->search(whole, 200, true);
            for (const char *k : {"files", "inside"})
                for (const QJsonValue &v : e.value(QLatin1String(k)).toArray()) exact.insert(v.toObject().value(QLatin1String("path")).toString());
        }
        auto gather = [&](bool picture, int *total) {
            QJsonArray list;
            const Scale scale = scaleFor(picture, asked);
            const QList<Store::Hit> hits = closer(m_store.closest(to, picture, kLookAt), with ? m_store.closest(*with, picture, kLookAt) : QList<Store::Hit>());
            float best = 0;
            for (const Store::Hit &h : hits) {
                // Far behind the closest one: not worth showing, however it would do alone
                if (h.close < scale.some || (best > 0 && h.close < best - scale.behind)) break;
                const QJsonObject j = shown(h, scale.bars(h.close), q, time);
                if (j.isEmpty() || exact.contains(j.value(QLatin1String("path")).toString())) continue;
                if (!folder.isEmpty() && !j.value(QLatin1String("path")).toString().startsWith(folder + QLatin1Char('/'))) continue;
                if (best == 0) best = h.close;
                ++*total;
                if (list.size() < limit) list.append(j);
            }
            return list;
        };
        int files = 0, photos = 0;
        QJsonArray papers = kind == QLatin1String("photos") ? QJsonArray() : gather(false, &files);
        QJsonArray seen = pictures() ? gather(true, &photos) : QJsonArray();
        if (time.valid() && papers.isEmpty() && seen.isEmpty()) {
            // Nothing from then: whatever the time, and said so
            time = {};
            if (kind != QLatin1String("photos")) papers = gather(false, &files);
            if (pictures()) seen = gather(true, &photos);
            if (!papers.isEmpty() || !seen.isEmpty()) {
                QJsonObject t = out.value(QLatin1String("time")).toObject();
                t["nothing"] = true;
                out["time"] = t;
            }
        }
        out["state"] = "ready";
        out["filesTotal"] = files;
        out["photos"] = seen;
        out["photosTotal"] = photos;
        // Which of the two is the better answer, each on its own scale
        auto strength = [](const QJsonArray &l, const Scale &s) { return l.isEmpty() ? 0.0f : s.share(float(l.first().toObject().value(QLatin1String("close")).toDouble())); };
        out["first"] = strength(seen, kPictureScale) > strength(papers, kPaperScale) ? "photos" : "files";
        if (m_counts.files == 0 || m_countsAt == 0) m_counts = m_store.counts(pictures());
        if (m_counts.read < m_counts.files) out["soFar"] = QJsonObject{{"read", m_counts.read}, {"files", m_counts.files}};
        for (qsizetype i = 0; i < papers.size(); ++i) {
            QJsonObject j = papers.at(i).toObject();
            const QString in = j.value(QLatin1String("tongue")).toString();
            if (!in.isEmpty() && !asked.isEmpty() && in != asked) j["inName"] = tongueName(in);
            papers[i] = j;
        }
        if (!options.value(QLatin1String("marks")).toBool() || papers.isEmpty()) {
            out["files"] = papers;
            then(out);
            return;
        }
        mark(papers, to, [out, then](const QJsonArray &marked) mutable {
            out["files"] = marked;
            then(out);
        });
    });
}

// The closest sentence of each file's closest passage, marked
void Meaning::mark(QJsonArray files, const Vec &to, const std::function<void(const QJsonArray &)> &then)
{
    struct One
    {
        qsizetype file;
        Passage place;
    };
    auto ones = std::make_shared<QList<One>>();
    QJsonArray items;
    for (qsizetype i = 0; i < qMin<qsizetype>(files.size(), 4); ++i) {
        const QJsonObject j = files.at(i).toObject();
        const QString text = m_store.partText(qint64(j.value(QLatin1String("part")).toDouble()));
        const QJsonArray p = j.value(QLatin1String("passage")).toArray();
        const QList<Passage> all = sentences(text, p.at(0).toInt(), p.at(1).toInt());
        for (qsizetype s = 0; s < qMin<qsizetype>(all.size(), 8) && items.size() < 32; ++s) {
            ones->append({i, all[s]});
            items.append(paperText({}, text.mid(all[s].at, all[s].length)));
        }
    }
    if (items.isEmpty()) { then(files); return; }
    m_embedder->ask(items, true, [this, ones, files, to, then](const QString &why, const QList<QList<float>> &numbers) mutable {
        if (why.isEmpty() && m_store.isOpen()) {
            QHash<qsizetype, QPair<float, Passage>> best;
            for (qsizetype n = 0; n < qMin(ones->size(), numbers.size()); ++n) {
                Vec v;
                if (!settle(numbers[n].constData(), numbers[n].size(), Side::Paper, &v)) continue;
                const float c = closeness(to, v);
                const One &o = ones->at(n);
                if (!best.contains(o.file) || c > best[o.file].first) best[o.file] = {c, o.place};
            }
            for (auto it = best.cbegin(); it != best.cend(); ++it) {
                QJsonObject j = files.at(it.key()).toObject();
                const QJsonArray p = j.value(QLatin1String("passage")).toArray();
                j["snippet"] = snippetOf(m_store.partText(qint64(j.value(QLatin1String("part")).toDouble())), {p.at(0).toInt(), p.at(1).toInt()}, it->second);
                j["mark"] = QJsonArray{it->second.at, it->second.length};
                files[it.key()] = j;
            }
        }
        then(files);
    });
}

void Meaning::preview(const QString &path, const Query &q, const QJsonObject &options, const Answer &then)
{
    const qint64 id = m_index->isOpen() ? m_index->idOf(path) : 0;
    QJsonObject out = id ? m_index->file(id) : QJsonObject();
    if (!on() || !m_store.isOpen() || out.isEmpty()) { then({}); return; }
    QString words = q.words.join(QLatin1Char(' '));
    const When time = options.value(QLatin1String("anyTime")).toBool() ? When() : when(words, QDate::currentDate());
    const QString all = words;
    if (time.valid() && !time.rest.trimmed().isEmpty()) words = time.rest;
    const bool picture = options.value(QLatin1String("picture")).toBool();
    const QString asked = tongue(words);
    out["yourWords"] = words;
    out["askedName"] = tongueName(asked);
    out["at"] = double(takenAt(out));
    const QStringList missing = m_index->missing(id, telling(words.split(QLatin1Char(' '), Qt::SkipEmptyParts)));
    out["missing"] = QJsonArray::fromStringList(missing);
    vectorsOf(words, words == all ? QString() : all, [this, out, id, picture, asked, then](const QString &why, const Vec &to, const Vec *with) mutable {
        if (!why.isEmpty() || !m_store.isOpen()) { then(out); return; }
        // Its closest passage, or the picture itself
        Store::Hit hit;
        for (const Store::Hit &h : closer(m_store.closest(to, picture, 1 << 20), with ? m_store.closest(*with, picture, 1 << 20) : QList<Store::Hit>()))
            if (h.file == id) { hit = h; break; }
        if (!hit.file) { then(out); return; }
        out["picture"] = picture;
        out["closeness"] = scaleFor(picture, asked).bars(hit.close);
        if (picture) { then(out); return; }
        int n = 0;
        const QString text = m_store.partText(hit.part, &n);
        out["page"] = n + 1;
        const QString in = tongue(text.left(4000));
        if (!in.isEmpty() && !asked.isEmpty() && in != asked) out["inName"] = tongueName(in);
        QJsonObject j{{"part", double(hit.part)}, {"passage", QJsonArray{hit.at, hit.length}}};
        mark(QJsonArray{j}, to, [out, text, hit, then](const QJsonArray &marked) mutable {
            const QJsonArray m = marked.at(0).toObject().value(QLatin1String("mark")).toArray();
            const int at = m.isEmpty() ? hit.at : m.at(0).toInt(), length = m.isEmpty() ? hit.length : m.at(1).toInt();
            out["mark"] = text.mid(at, length).simplified();
            // A page's worth around it
            int from = qMax(0, at - 500);
            if (from > 0) from = qMax(from, int(text.lastIndexOf(QLatin1Char('\n'), at - 250)) + 1);
            out["text"] = (from > 0 ? QStringLiteral("…") : QString()) + text.mid(from, at - from) + QChar(1) + text.mid(at, length) + QChar(2)
                          + text.mid(at + length, 4000);
            then(out);
        });
    });
}

void Meaning::similar(const QString &path, const QString &words, const QJsonObject &options, const QByteArray &thumb, const QStringList &text, const Answer &then)
{
    QJsonObject out{{"path", path}};
    if (!on()) { out["state"] = "off"; then(out); return; }
    if (!m_store.isOpen() || !m_embedder->have("words")) { out["state"] = "model"; then(out); return; }
    m_unload.start();
    const qint64 id = m_index->idOf(path);
    const QJsonObject file = id ? m_index->file(id) : QJsonObject();
    const bool picture = !thumb.isEmpty() || file.value(QLatin1String("group")).toString() == QLatin1String("photo");
    if (picture && !pictures()) { out["state"] = "pictures"; then(out); return; }
    const int limit = qBound(1, options.value(QLatin1String("limit")).toInt(kSimilarMost), 200);
    out["name"] = QFileInfo(path).fileName();
    out["picture"] = picture;
    if (file.contains(QLatin1String("thumb"))) out["thumb"] = file.value(QLatin1String("thumb"));
    // (one from outside the index has no small picture kept: the sealed reader's, for the box to show)
    else if (picture && thumb.startsWith("\xff\xd8")) out["thumbData"] = QString(QLatin1String("data:image/jpeg;base64,") + QString::fromLatin1(thumb.toBase64()));
    auto look = [this, out, id, picture, limit, words, then](const Vec &like) mutable {
        auto list = [this, out, id, picture, limit, then](const Vec &to, const Scale &scale) mutable {
            QJsonArray files;
            int total = 0;
            float best = 0;
            for (const Store::Hit &h : m_store.closest(to, picture, kLookAt)) {
                if (h.file == id) continue;
                if (h.close < scale.some || (best > 0 && h.close < best - scale.behind)) break;
                best = std::max(best, h.close);
                const QJsonObject j = shown(h, scale.bars(h.close), {}, {});
                if (j.isEmpty()) continue;
                ++total;
                if (files.size() < limit) files.append(j);
            }
            out["state"] = "ready";
            out[picture ? "photos" : "files"] = files;
            out[picture ? "photosTotal" : "filesTotal"] = total;
            out["first"] = picture ? "photos" : "files";
            then(out);
        };
        if (words.trimmed().isEmpty()) { list(like, picture ? kLikePictureScale : kLikePaperScale); return; }
        vectorOf(words, [like, list, out, then](const QString &why, const Vec &to) mutable {
            if (!why.isEmpty()) {
                out["state"] = "trouble";
                out["trouble"] = trouble(why, true);
                then(out);
                return;
            }
            // Like it, and like the words: the words count for more, as there's always less likeness between words and pictures
            Vec both;
            for (int i = 0; i < kNumbers; ++i) both[size_t(i)] = like[size_t(i)] * kLikeShare + to[size_t(i)] * (1 - kLikeShare);
            unit(&both);
            list(both, kLikeAndWordsScale);
        });
    };
    Vec known;
    if (id && m_store.numbersOf(id, picture, &known)) { look(known); return; }
    // Not read yet, or from outside the home folder: read now
    QJsonArray items;
    if (picture) {
        QByteArray jpeg = thumb;
        if (jpeg.isEmpty()) {
            QFile t(file.value(QLatin1String("thumb")).toString());
            if (t.open(QIODevice::ReadOnly)) jpeg = t.readAll();
        }
        if (jpeg.startsWith("\xff\xd8")) items.append(pictureItem(jpeg));
    } else {
        QStringList pages = text;
        if (pages.isEmpty() && id)
            for (const Store::Part &p : m_store.partsOf(id)) pages << p.text;
        for (const QString &t : std::as_const(pages))
            for (const Passage &p : passages(t))
                if (items.size() < 8) items.append(paperText(QFileInfo(path).completeBaseName(), t.mid(p.at, p.length)));
    }
    if (items.isEmpty()) { out["state"] = "unreadable"; then(out); return; }
    m_embedder->ask(items, true, [look, out, picture, then](const QString &why, const QList<QList<float>> &numbers) mutable {
        Vec all{};
        int n = 0;
        for (const QList<float> &x : numbers) {
            Vec v;
            if (!settle(x.constData(), x.size(), picture ? Side::Picture : Side::Paper, &v)) continue;
            for (int i = 0; i < kNumbers; ++i) all[size_t(i)] += v[size_t(i)];
            ++n;
        }
        if (!why.isEmpty() || !n || !unit(&all)) {
            out["state"] = "trouble";
            out["trouble"] = trouble(why.isEmpty() ? QStringLiteral("engine") : why, true);
            then(out);
            return;
        }
        look(all);
    });
}

void Meaning::read(const QString &path, const QString &question, int letters, const Answer &then)
{
    const qint64 id = m_index->isOpen() ? m_index->idOf(path) : 0;
    if (!on() || !m_store.isOpen() || !id) { then({}); return; }
    letters = qBound(500, letters, 40000);
    vectorOf(question, [this, id, letters, path, then](const QString &why, const Vec &to) {
        if (!m_store.isOpen()) { then({}); return; }
        QJsonObject out{{"path", path}, {"name", QFileInfo(path).fileName()}};
        const QList<Store::Part> parts = m_store.partsOf(id);
        const QList<Store::Hit> close = why.isEmpty() ? m_store.within(id, to) : QList<Store::Hit>();
        int size = 0;
        for (const Store::Part &p : parts) size += int(p.text.size()) + 20;
        QHash<qint64, int> pageOf;
        for (const Store::Part &p : parts) pageOf.insert(p.id, p.n + 1);
        if (!close.isEmpty()) out["page"] = pageOf.value(close.first().part);
        out["pages"] = int(parts.size());
        QString text;
        auto page = [&](int n) { if (parts.size() > 1) text += QStringLiteral("[page %1]\n").arg(n); };
        if (size <= letters || close.isEmpty()) {
            for (const Store::Part &p : parts) {
                if (text.size() + p.text.size() > letters) { text += p.text.left(letters - text.size()); break; }
                page(p.n + 1);
                text += p.text.trimmed() + QStringLiteral("\n\n");
            }
            out["whole"] = size <= letters;
        } else {
            // A long one: what's closest to the question, in the order it stands in the file
            QList<Store::Hit> some;
            int room = letters;
            for (const Store::Hit &h : close) {
                if (h.length + 20 > room) break;
                room -= h.length + 20;
                some << h;
            }
            std::sort(some.begin(), some.end(), [&](const Store::Hit &a, const Store::Hit &b) {
                return pageOf.value(a.part) != pageOf.value(b.part) ? pageOf.value(a.part) < pageOf.value(b.part) : a.at < b.at;
            });
            QHash<qint64, QString> textOf;
            for (const Store::Part &p : parts) textOf.insert(p.id, p.text);
            for (const Store::Hit &h : std::as_const(some)) {
                page(pageOf.value(h.part));
                text += textOf.value(h.part).mid(h.at, h.length).trimmed() + QStringLiteral("\n…\n");
            }
            out["whole"] = false;
        }
        out["text"] = text.trimmed();
        then(out);
    });
}

QJsonObject Meaning::topic(const QString &id, bool album, int limit)
{
    const int t = topicIndex(id);
    QJsonObject out{{"id", id}};
    if (t < 0 || !m_store.isOpen()) return out;
    int total = 0;
    QJsonArray files;
    for (qint64 f : m_store.inTopic(id, album, qBound(1, limit, 5000), &total)) {
        QJsonObject j = m_index->file(f);
        if (j.isEmpty()) continue;
        j["at"] = double(takenAt(j));
        j.remove(QLatin1String("meta"));
        files.append(j);
    }
    out["label"] = topicLabel(topics()[t]);
    out["files"] = files;
    out["total"] = total;
    return out;
}

QJsonObject Meaning::albums()
{
    QJsonObject out{{"on", on()}, {"pictures", pictures()}, {"here", m_embedder->have("pictures")}};
    if (!m_store.isOpen() || !pictures()) return out;
    if (QDateTime::currentSecsSinceEpoch() - m_countsAt > 10) {
        m_counts = m_store.counts(true);
        m_countsAt = QDateTime::currentSecsSinceEpoch();
    }
    out["albums"] = m_store.albums(4);
    out["read"] = m_counts.pictures;
    return out;
}
}
