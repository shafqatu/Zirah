// SPDX-License-Identifier: GPL-3.0-or-later
#include "readaloud.h"

#include "shell.h"
#include "typing.h"

#include <QClipboard>
#include <QDBusConnection>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMimeData>
#include <QQmlEngine>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTextBoundaryFinder>

#include <algorithm>
#include <cmath>

namespace {

ReadAloud *s_instance = nullptr;
ReadAloudBus *s_bus = nullptr;

const char *kPlayer = "/usr/libexec/zirah/zirah-read-play";
const char *kVoices = "/var/lib/zirah-read";
const char *kList = "/usr/share/zirah/read/voices.json";
constexpr int kAhead = 3;            // sentences made before they're needed
constexpr int kMaxText = 200000;     // a long chapter
constexpr int kMaxSentence = 600;    // longer ones are read in parts

const QJsonObject &list()
{
    static QJsonObject l;
    if (l.isEmpty()) {
        QFile f(QString::fromLatin1(kList));
        if (f.open(QIODevice::ReadOnly)) l = QJsonDocument::fromJson(f.readAll()).object();
    }
    return l;
}

// The person's choice of voice for each language (Control Panel or the card's picker)
QString choicesPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/read-voices.json");
}

QJsonObject choices()
{
    QFile f(choicesPath());
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
}

bool voiceHere(const QJsonObject &v)
{
    const QString base = QString::fromLatin1(kVoices) + QLatin1Char('/') + v.value(QLatin1String("id")).toString() + QStringLiteral(".onnx");
    return QFileInfo(base).size() == qint64(v.value(QLatin1String("bytes")).toDouble())
           && QFileInfo(base + QStringLiteral(".json")).size() == qint64(v.value(QLatin1String("configBytes")).toDouble());
}

QString nameOf(const QString &code)
{
    const QLocale l(code == QLatin1String("fil") ? QStringLiteral("fil_PH") : code);
    QString n = l.nativeLanguageName();
    if (code == QLatin1String("pt_BR")) n += QStringLiteral(" (") + l.nativeTerritoryName() + QLatin1Char(')');
    // (Qt names "en" after its first country, "American English": every English is English here)
    if (code == QLatin1String("en")) n = QStringLiteral("English");
    if (n.isEmpty()) n = code;
    return n.left(1).toUpper() + n.mid(1);
}

// Zirah's language for a locale ("en_GB" → en, "pt_BR" stays, "nn" → nb)
QString zirahCode(const QString &code)
{
    if (code == QLatin1String("pt_BR") || code == QLatin1String("zh_CN")) return code;
    QString first = code.section(QLatin1Char('_'), 0, 0).section(QLatin1Char('.'), 0, 0);
    if (first == QLatin1String("no") || first == QLatin1String("nn")) first = QStringLiteral("nb");
    if (first == QLatin1String("zh")) return QStringLiteral("zh_CN");
    if (first == QLatin1String("tl")) first = QStringLiteral("fil");
    return first;
}

// A few of each language's most common words: enough to tell the Latin-letter
// languages apart in a sentence or two
const QHash<QString, QStringList> &commonWords()
{
    static const QHash<QString, QStringList> w{
        {QStringLiteral("en"), {"the", "and", "of", "to", "is", "in", "that", "it", "was", "for", "you", "with", "this", "are", "have"}},
        {QStringLiteral("de"), {"der", "die", "und", "das", "ist", "nicht", "ein", "zu", "den", "mit", "sich", "auf", "ich", "es", "eine"}},
        {QStringLiteral("fr"), {"le", "la", "et", "les", "des", "est", "un", "une", "du", "que", "pas", "pour", "dans", "il", "qui"}},
        {QStringLiteral("es"), {"el", "la", "de", "que", "y", "en", "los", "es", "un", "una", "por", "con", "para", "las", "del"}},
        {QStringLiteral("it"), {"il", "di", "che", "e", "la", "un", "per", "non", "una", "sono", "del", "della", "gli", "con", "è"}},
        {QStringLiteral("pt"), {"o", "a", "de", "que", "e", "do", "da", "em", "um", "uma", "não", "para", "os", "com", "é"}},
        {QStringLiteral("nl"), {"de", "het", "een", "van", "en", "is", "dat", "niet", "op", "te", "zijn", "met", "voor", "ik", "ook"}},
        {QStringLiteral("sv"), {"och", "att", "det", "som", "en", "är", "på", "inte", "med", "för", "jag", "har", "av", "till", "den"}},
        {QStringLiteral("da"), {"og", "at", "det", "er", "en", "til", "på", "ikke", "som", "med", "for", "jeg", "har", "af", "den"}},
        {QStringLiteral("nb"), {"og", "at", "det", "er", "en", "til", "på", "ikke", "som", "med", "for", "jeg", "har", "av", "den"}},
        {QStringLiteral("fi"), {"ja", "on", "ei", "se", "että", "oli", "hän", "mutta", "kun", "ole", "tai", "niin", "kuin", "joka", "myös"}},
        {QStringLiteral("pl"), {"i", "w", "nie", "na", "się", "jest", "to", "że", "z", "do", "jak", "ale", "co", "tak", "po"}},
        {QStringLiteral("cs"), {"a", "je", "se", "v", "na", "to", "že", "s", "z", "do", "jsem", "ale", "jak", "si", "není"}},
        {QStringLiteral("sk"), {"a", "je", "sa", "v", "na", "to", "že", "s", "z", "do", "som", "ale", "ako", "si", "nie"}},
        {QStringLiteral("hu"), {"a", "az", "és", "hogy", "nem", "is", "egy", "van", "meg", "de", "már", "csak", "volt", "ez", "mint"}},
        {QStringLiteral("ro"), {"și", "de", "în", "la", "este", "nu", "cu", "pe", "o", "un", "că", "să", "din", "care", "mai"}},
        {QStringLiteral("hr"), {"i", "je", "u", "na", "se", "da", "su", "za", "ne", "od", "što", "kao", "ali", "biti", "sam"}},
        {QStringLiteral("sl"), {"in", "je", "v", "na", "se", "da", "so", "za", "ne", "od", "kot", "ki", "pa", "tudi", "sem"}},
        {QStringLiteral("et"), {"ja", "on", "ei", "et", "see", "oli", "ka", "kui", "mis", "aga", "või", "nii", "siis", "oma", "mitte"}},
        {QStringLiteral("lv"), {"un", "ir", "ar", "uz", "par", "kas", "no", "ka", "bet", "vai", "arī", "tas", "es", "nav", "lai"}},
        {QStringLiteral("lt"), {"ir", "yra", "kad", "su", "į", "iš", "bet", "tai", "ar", "kaip", "jis", "ne", "o", "aš", "buvo"}},
        {QStringLiteral("tr"), {"ve", "bir", "bu", "da", "de", "için", "ile", "çok", "ne", "ben", "o", "değil", "gibi", "daha", "var"}},
        {QStringLiteral("id"), {"yang", "dan", "di", "itu", "dengan", "untuk", "tidak", "ini", "dari", "dalam", "akan", "pada", "juga", "saya", "ke"}},
        {QStringLiteral("ms"), {"yang", "dan", "di", "itu", "dengan", "untuk", "tidak", "ini", "dari", "dalam", "akan", "pada", "juga", "saya", "kepada"}},
        {QStringLiteral("vi"), {"và", "của", "là", "có", "không", "được", "trong", "cho", "những", "một", "người", "này", "với", "các", "đã"}},
        {QStringLiteral("fil"), {"ang", "ng", "sa", "na", "at", "mga", "ay", "hindi", "ko", "ako", "siya", "ito", "para", "may", "kung"}},
        {QStringLiteral("sw"), {"na", "ya", "wa", "kwa", "ni", "za", "la", "katika", "kuwa", "hii", "huu", "lakini", "pia", "kama", "sana"}},
        {QStringLiteral("af"), {"die", "en", "van", "is", "nie", "het", "in", "te", "dat", "op", "vir", "met", "ek", "sy", "was"}},
        {QStringLiteral("ca"), {"el", "la", "de", "i", "que", "a", "en", "és", "els", "les", "per", "amb", "un", "una", "del"}},
    };
    return w;
}

const char *kSample = QT_TRANSLATE_NOOP("ReadAloud", "This is how I sound when I read to you.");

}   // namespace

// ---- D-Bus ----

ReadAloudBus::ReadAloudBus(ReadAloud *r) : QObject(r), m_r(r)
{
    connect(r, &ReadAloud::reached, this, &ReadAloudBus::Reached);
    connect(r, &ReadAloud::ended, this, &ReadAloudBus::Ended);
}

uint ReadAloudBus::Read(const QString &text, int from)
{
    return m_r->read(text.left(kMaxText), from, true);
}

void ReadAloudBus::Stop() { m_r->stop(); }

void ReadAloudBus::Sample(const QString &voice, const QString &language) { m_r->sample(voice, language); }

// ---- the reading ----

ReadAloud::ReadAloud(QObject *parent) : QObject(parent)
{
    s_instance = this;
    s_bus = new ReadAloudBus(this);
    QDBusConnection::sessionBus().registerObject(QStringLiteral("/org/zirah/Shell/ReadAloud"), s_bus, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals);
    // Never on a locked screen: the reading stops when the computer locks
    m_lockWatch.setInterval(1000);
    connect(&m_lockWatch, &QTimer::timeout, this, [this] { if (Typing::locked()) stop(); });
}

ReadAloud::~ReadAloud()
{
    stopPlayer();
    if (s_instance == this) s_instance = nullptr;
}

ReadAloud *ReadAloud::instance() { return s_instance; }

ReadAloud *ReadAloud::create(QQmlEngine *, QJSEngine *)
{
    ReadAloud *r = s_instance ? s_instance : new ReadAloud(nullptr);
    QQmlEngine::setObjectOwnership(r, QQmlEngine::CppOwnership);
    return r;
}

void ReadAloud::setState(const QString &state, const QString &why)
{
    if (state == m_state && why == m_why) return;
    m_state = state;
    m_why = why;
    if (state == QLatin1String("off")) m_lockWatch.stop();
    else m_lockWatch.start();
    emit changed();
    emit progressChanged();
}

QString ReadAloud::speed() const
{
    ShellController *c = ShellController::instance();
    const QString s = c ? c->prefs().value(QStringLiteral("read.speed")).toString() : QString();
    return speeds().contains(s) ? s : QStringLiteral("1.25");
}

QStringList ReadAloud::speeds() const
{
    return {QStringLiteral("0.75"), QStringLiteral("1"), QStringLiteral("1.25"), QStringLiteral("1.5"), QStringLiteral("1.75"), QStringLiteral("2")};
}

QString ReadAloud::languageName() const { return m_language.isEmpty() ? QString() : nameOf(m_language); }

QVariantList ReadAloud::voicesFor(const QString &language)
{
    QVariantList out;
    for (const QJsonValue &x : list().value(QLatin1String("voices")).toArray()) {
        const QJsonObject v = x.toObject();
        if (v.value(QLatin1String("language")).toString() != language) continue;
        const QString g = v.value(QLatin1String("gender")).toString();
        const QString region = v.value(QLatin1String("region")).toString();
        QString label = v.value(QLatin1String("name")).toString() + QStringLiteral(" · ") + QCoreApplication::translate("ReadAloud", "natural");
        if (g == QLatin1String("woman")) label += QStringLiteral(" · ") + QCoreApplication::translate("ReadAloud", "woman");
        else if (g == QLatin1String("man")) label += QStringLiteral(" · ") + QCoreApplication::translate("ReadAloud", "man");
        out.append(QVariantMap{{"id", v.value(QLatin1String("id")).toString()}, {"label", label}, {"region", region},
                               {"natural", true}, {"here", voiceHere(v)},
                               {"bytes", v.value(QLatin1String("bytes")).toDouble() + v.value(QLatin1String("configBytes")).toDouble()},
                               {"licence", v.value(QLatin1String("licence")).toString()}});
    }
    const QString espeak = list().value(QLatin1String("espeak")).toObject().value(language).toString();
    if (!espeak.isEmpty())
        out.append(QVariantMap{{"id", QStringLiteral("espeak:") + espeak}, {"label", QCoreApplication::translate("ReadAloud", "eSpeak NG · robotic")},
                               {"region", QString()}, {"natural", false}, {"here", true}, {"bytes", 0}, {"licence", QString()}});
    return out;
}

QString ReadAloud::chosenVoice(const QString &language)
{
    const QVariantList all = voicesFor(language);
    const QString chosen = choices().value(language).toString();
    for (const QVariant &v : all)
        if (v.toMap().value(QStringLiteral("id")).toString() == chosen && v.toMap().value(QStringLiteral("here")).toBool()) return chosen;
    // The first natural voice that's here, else eSpeak NG's
    for (const QVariant &v : all)
        if (v.toMap().value(QStringLiteral("here")).toBool()) return v.toMap().value(QStringLiteral("id")).toString();
    return QString();
}

QVariantList ReadAloud::voices() const
{
    QVariantList out;
    for (const QVariant &v : voicesFor(m_language))
        if (v.toMap().value(QStringLiteral("here")).toBool()) out.append(v);
    return out;
}

QString ReadAloud::voiceLabel() const
{
    for (const QVariant &v : voicesFor(m_language)) {
        const QVariantMap m = v.toMap();
        if (m.value(QStringLiteral("id")).toString() != m_voice) continue;
        const QString region = m.value(QStringLiteral("region")).toString();
        return languageName() + (region.isEmpty() ? QString() : QStringLiteral(" (") + region + QLatin1Char(')')) + QStringLiteral(" · ")
               + m.value(QStringLiteral("label")).toString().section(QStringLiteral(" · "), 1);
    }
    return languageName();
}

// The language the text is in: by its letters, then (for Latin letters) by
// its most common words, among the person's own languages first
QString ReadAloud::findLanguage(const QString &text, const QStringList &theirs)
{
    const QString sample = text.left(4000);
    int arabic = 0, urdu = 0, devanagari = 0, han = 0, latin = 0;
    for (const QChar c : sample) {
        const ushort u = c.unicode();
        if (u >= 0x0600 && u <= 0x06FF) {
            ++arabic;
            // Letters Urdu has and Arabic doesn't (ٹ ڈ ڑ ں ھ ہ ی ے)
            if (u == 0x0679 || u == 0x0688 || u == 0x0691 || u == 0x06BA || u == 0x06BE || u == 0x06C1 || u == 0x06CC || u == 0x06D2) ++urdu;
        } else if (u >= 0x0900 && u <= 0x097F) ++devanagari;
        else if (u >= 0x4E00 && u <= 0x9FFF) ++han;
        else if (c.isLetter() && u < 0x0250) ++latin;
    }
    const int most = std::max({arabic, devanagari, han, latin});
    if (most == 0) return theirs.value(0, QStringLiteral("en"));
    if (most == arabic) return urdu * 20 > arabic ? QStringLiteral("ur") : QStringLiteral("ar");
    if (most == devanagari) return QStringLiteral("hi");
    if (most == han) return QStringLiteral("zh_CN");
    // Latin letters: the language whose common words come up most
    QHash<QString, int> count;
    static const QRegularExpression word(QStringLiteral("[\\p{L}]+"));
    auto it = word.globalMatch(sample.toLower());
    int words = 0;
    while (it.hasNext() && words < 400) {
        const QString w = it.next().captured();
        ++words;
        for (auto l = commonWords().constBegin(); l != commonWords().constEnd(); ++l)
            if (l.value().contains(w)) ++count[l.key()];
    }
    QString best;
    int bestCount = 0;
    // The person's languages win a tie (Danish and Norwegian share their common words)
    for (const QString &l : theirs)
        if (count.value(l) > bestCount) { best = l; bestCount = count.value(l); }
    for (auto c = count.constBegin(); c != count.constEnd(); ++c)
        if (c.value() > bestCount * 1.3 + 1) { best = c.key(); bestCount = c.value(); }
    if (best.isEmpty()) best = theirs.value(0, QStringLiteral("en"));
    // Portuguese: Brazil's when that's the person's
    if (best == QLatin1String("pt") && theirs.contains(QStringLiteral("pt_BR"))) best = QStringLiteral("pt_BR");
    return best;
}

void ReadAloud::readSelection()
{
    if (Typing::locked()) return;
    m_wantSelection = true;
    stopPlayer();
    setState(QStringLiteral("taking"));
    // A Zirah app with the keyboard answers with Read (its sentence tinted, its
    // words marked, from the cursor when nothing is selected); the shell takes
    // the keyboard for the selection only when none did
    if (s_bus) emit s_bus->Wanted();
    QTimer::singleShot(250, this, [this] { if (m_wantSelection) emit wantKeyboard(true); });
    // Whatever happens, the card gives the keyboard back soon
    QTimer::singleShot(2500, this, [this] {
        if (!m_wantSelection) return;
        m_wantSelection = false;
        emit wantKeyboard(false);
        if (m_state == QLatin1String("taking")) setState(QStringLiteral("nothing"));
    });
}

void ReadAloud::takeSelection()
{
    if (!m_wantSelection) return;
    m_wantSelection = false;
    QClipboard *cb = QGuiApplication::clipboard();
    const auto secret = [](const QMimeData *d) {
        return d && (d->hasFormat(QStringLiteral("x-kde-passwordManagerHint")) || d->hasFormat(QStringLiteral("application/x-zirah-secret")));
    };
    QString text;
    if (cb->supportsSelection() && !secret(cb->mimeData(QClipboard::Selection))) text = cb->text(QClipboard::Selection);
    emit wantKeyboard(false);
    if (text.trimmed().isEmpty()) {
        setState(QStringLiteral("nothing"));
        QTimer::singleShot(4000, this, [this] { if (m_state == QLatin1String("nothing")) setState(QStringLiteral("off")); });
        return;
    }
    read(text.left(kMaxText), 0, false);
}

uint ReadAloud::read(const QString &text, int from, bool fromApp)
{
    if (Typing::locked() || text.trimmed().isEmpty()) return 0;
    // (an app answered Super+R itself: the selection isn't needed)
    if (fromApp) m_wantSelection = false;
    stopPlayer();
    if (m_id) emit ended(m_id);
    m_text = text;
    m_id = fromApp ? ++m_nextId : 0;
    ShellController *c = ShellController::instance();
    QStringList theirs;
    for (const QString &l : (c ? c->prefs().value(QStringLiteral("region.languages")).toString() : QString()).split(QLatin1Char(':'), Qt::SkipEmptyParts))
        theirs << zirahCode(l);
    theirs << zirahCode(QLocale::system().name());
    m_language = findLanguage(m_text, theirs);
    m_voice = chosenVoice(m_language);
    split();
    m_at = 0;
    for (int i = 0; i < m_sentences.size(); ++i)
        if (m_sentences.at(i).end > from) { m_at = i; break; }
    if (m_sentences.isEmpty()) { setState(QStringLiteral("nothing")); return 0; }
    if (m_voice.isEmpty()) {
        setState(QStringLiteral("no-voice"), QCoreApplication::translate("ReadAloud", "No voice reads %1 yet.").arg(languageName()));
        return 0;
    }
    m_paused = false;
    startPlayer();
    return m_id;
}

// Sentences, each with its words (letters or digits), cut at a long one's commas or spaces
void ReadAloud::split()
{
    m_sentences.clear();
    QTextBoundaryFinder s(QTextBoundaryFinder::Sentence, m_text);
    int start = 0;
    const auto add = [this](int a, int b) {
        while (a < b && m_text.at(a).isSpace()) ++a;
        while (b > a && m_text.at(b - 1).isSpace()) --b;
        if (b <= a) return;
        Sentence x;
        x.start = a;
        x.end = b;
        QTextBoundaryFinder w(QTextBoundaryFinder::Word, m_text.mid(a, b - a));
        int ws = 0;
        for (int at = w.toNextBoundary(); at >= 0; at = w.toNextBoundary()) {
            const QString piece = m_text.mid(a + ws, at - ws);
            if (std::any_of(piece.begin(), piece.end(), [](QChar c) { return c.isLetterOrNumber(); })) x.words.append(qMakePair(a + ws, a + at));
            ws = at;
        }
        if (!x.words.isEmpty()) m_sentences.append(x);
    };
    for (int at = s.toNextBoundary(); at >= 0; at = s.toNextBoundary()) {
        int a = start;
        while (at - a > kMaxSentence) {
            int cut = a + kMaxSentence;
            const int comma = m_text.lastIndexOf(QRegularExpression(QStringLiteral("[,;:]")), cut);
            const int space = m_text.lastIndexOf(QLatin1Char(' '), cut);
            if (comma > a + kMaxSentence / 3) cut = comma + 1;
            else if (space > a + kMaxSentence / 3) cut = space;
            add(a, cut);
            a = cut;
        }
        add(a, at);
        start = at;
    }
}

void ReadAloud::startPlayer()
{
    m_out.clear();
    m_sent = m_at;
    m_playing = -1;
    m_word = -1;
    if (!QFileInfo(QString::fromLatin1(kPlayer)).isExecutable()) {
        setState(QStringLiteral("error"), QCoreApplication::translate("ReadAloud", "Read aloud isn't on this computer."));
        return;
    }
    m_player = new QProcess(this);
    m_player->setProcessChannelMode(QProcess::SeparateChannels);
    m_player->setStandardErrorFile(QProcess::nullDevice());
    connect(m_player, &QProcess::readyReadStandardOutput, this, &ReadAloud::readPlayer);
    connect(m_player, &QProcess::finished, this, &ReadAloud::playerGone);
    m_player->start(QString::fromLatin1(kPlayer), {QStringLiteral("--voice"), m_voice});
    setState(QStringLiteral("starting"));
}

void ReadAloud::stopPlayer()
{
    if (!m_player) return;
    QProcess *p = m_player;
    m_player = nullptr;
    p->disconnect(this);
    p->closeWriteChannel();
    p->terminate();
    QTimer::singleShot(2000, p, [p] { p->kill(); });
    connect(p, &QProcess::finished, p, &QObject::deleteLater);
    m_playing = -1;
}

void ReadAloud::sendAhead()
{
    if (!m_player || m_state == QLatin1String("starting")) return;
    const double s = speed().toDouble();
    while (m_sent < m_sentences.size() && m_sent < std::max(m_at, m_playing) + kAhead) {
        const Sentence &x = m_sentences.at(m_sent);
        const QJsonObject o{{"say", m_text.mid(x.start, x.end - x.start)}, {"speed", s}, {"n", m_sent}};
        m_player->write(QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n');
        ++m_sent;
    }
}

void ReadAloud::readPlayer()
{
    if (!m_player) return;
    m_out += m_player->readAllStandardOutput();
    int nl;
    while ((nl = m_out.indexOf('\n')) >= 0) {
        const QJsonObject o = QJsonDocument::fromJson(m_out.left(nl)).object();
        m_out.remove(0, nl + 1);
        if (o.contains(QLatin1String("error"))) {
            const QString why = o.value(QLatin1String("error")).toString();
            stopPlayer();
            setState(QStringLiteral("error"), why);
            if (m_id) emit ended(m_id);
            return;
        }
        if (o.value(QLatin1String("ready")).toBool()) {
            if (m_sampling) {
                // A sentence in the voice's own language (voices.json "samples")
                QString words = list().value(QLatin1String("samples")).toObject().value(m_language).toString();
                if (words.isEmpty()) words = QCoreApplication::translate("ReadAloud", kSample);
                m_player->write(QJsonDocument(QJsonObject{{"say", words}, {"speed", speed().toDouble()}, {"n", 0}}).toJson(QJsonDocument::Compact) + '\n');
                continue;
            }
            setState(m_paused ? QStringLiteral("paused") : QStringLiteral("reading"));
            if (m_paused) m_player->write("{\"pause\":true}\n");
            sendAhead();
            continue;
        }
        if (m_sampling) {
            if (o.contains(QLatin1String("done"))) { m_sampling = false; stopPlayer(); setState(QStringLiteral("off")); }
            continue;
        }
        if (o.contains(QLatin1String("start"))) {
            const int n = o.value(QLatin1String("start")).toInt();
            if (n < 0 || n >= m_sentences.size()) continue;
            m_playing = n;
            m_at = n;
            m_word = -1;
            Sentence &x = m_sentences[n];
            x.seconds = o.value(QLatin1String("seconds")).toDouble();
            // How long the rest will take, from how long the sentences so far took
            if (x.end > x.start && x.seconds > 0)
                m_secondsPerChar = m_secondsPerChar * 0.6 + 0.4 * (x.seconds / (x.end - x.start));
            emit reached(m_id, x.start, x.end, -1, -1);
            emit progressChanged();
            sendAhead();
        } else if (o.contains(QLatin1String("mark"))) {
            const int n = o.value(QLatin1String("mark")).toInt();
            if (n != m_playing || n < 0 || n >= m_sentences.size()) continue;
            const Sentence &x = m_sentences.at(n);
            const int at = o.value(QLatin1String("at")).toInt(-1);
            int k = o.value(QLatin1String("k")).toInt();
            // eSpeak NG says where (in characters of the sentence): the word starting there or after
            if (at >= 0) {
                const QString said = m_text.mid(x.start, x.end - x.start);
                int units = 0, chars = 0;
                while (units < said.size() && chars < at) { units += said.at(units).isHighSurrogate() ? 2 : 1; ++chars; }
                k = int(x.words.size()) - 1;
                for (int i = 0; i < x.words.size(); ++i)
                    if (x.words.at(i).first >= x.start + units - 1) { k = i; break; }
            }
            k = std::clamp(k, 0, int(x.words.size()) - 1);
            if (k <= m_word) continue;
            // Control Panel › Voice typing & reading: "Mark each word as it's said"
            ShellController *c = ShellController::instance();
            if (c && !c->prefs().value(QStringLiteral("read.mark"), true).toBool()) continue;
            m_word = k;
            emit reached(m_id, x.start, x.end, x.words.at(k).first, x.words.at(k).second);
            emit progressChanged();
        } else if (o.contains(QLatin1String("done"))) {
            const int n = o.value(QLatin1String("done")).toInt();
            if (n == m_sentences.size() - 1) { finish(); return; }
            if (n == m_playing) { m_at = n + 1; m_playing = -1; emit progressChanged(); }
            sendAhead();
        }
    }
}

void ReadAloud::playerGone()
{
    if (!sender() || sender() != m_player) return;
    m_player->deleteLater();
    m_player = nullptr;
    if (m_sampling) { m_sampling = false; setState(QStringLiteral("off")); return; }
    if (m_state == QLatin1String("reading") || m_state == QLatin1String("starting") || m_state == QLatin1String("paused")) {
        setState(QStringLiteral("error"), QCoreApplication::translate("ReadAloud", "Read aloud stopped."));
        if (m_id) emit ended(m_id);
    }
}

void ReadAloud::finish()
{
    stopPlayer();
    if (m_id) emit ended(m_id);
    m_id = 0;
    m_text.clear();
    m_sentences.clear();
    m_at = 0;
    setState(QStringLiteral("off"));
}

void ReadAloud::restartAt(int sentence)
{
    if (m_sentences.isEmpty()) return;
    m_at = std::clamp(sentence, 0, int(m_sentences.size()) - 1);
    m_playing = -1;
    m_word = -1;
    if (!m_player) { startPlayer(); return; }
    m_player->write("{\"flush\":true}\n");
    m_sent = m_at;
    if (m_paused) {
        // Shown where it would go on from
        const Sentence &x = m_sentences.at(m_at);
        emit reached(m_id, x.start, x.end, -1, -1);
    }
    sendAhead();
    emit progressChanged();
}

void ReadAloud::togglePause()
{
    if (m_state != QLatin1String("reading") && m_state != QLatin1String("paused")) return;
    m_paused = !m_paused;
    if (m_player) m_player->write(m_paused ? "{\"pause\":true}\n" : "{\"pause\":false}\n");
    setState(m_paused ? QStringLiteral("paused") : QStringLiteral("reading"));
}

void ReadAloud::next()
{
    if (m_at + 1 < m_sentences.size()) restartAt((m_playing >= 0 ? m_playing : m_at) + 1);
}

void ReadAloud::back()
{
    // Back to the start of this sentence, or the one before when it has only just begun
    const int now = m_playing >= 0 ? m_playing : m_at;
    restartAt(m_word <= 1 ? now - 1 : now);
}

void ReadAloud::stop()
{
    if (m_state == QLatin1String("off")) return;
    m_wantSelection = false;
    emit wantKeyboard(false);
    finish();
}

void ReadAloud::setSpeed(const QString &s)
{
    if (!speeds().contains(s)) return;
    if (ShellController *c = ShellController::instance()) c->setPref(QStringLiteral("read.speed"), s);
    emit changed();
    // From the sentence being read, at the new speed
    if (m_player && !m_sampling) restartAt(m_playing >= 0 ? m_playing : m_at);
}

void ReadAloud::setVoice(const QString &id)
{
    bool known = false;
    QString language;
    for (const QString &l : list().value(QLatin1String("espeak")).toObject().keys())
        for (const QVariant &v : voicesFor(l))
            if (v.toMap().value(QStringLiteral("id")).toString() == id) { known = true; language = l; }
    if (!known) return;
    QJsonObject c = choices();
    c.insert(language, id);
    QDir().mkpath(QFileInfo(choicesPath()).absolutePath());
    QSaveFile f(choicesPath());
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(c).toJson());
        f.commit();
    }
    if (language == m_language && id != m_voice && !m_sampling && m_player) {
        m_voice = id;
        const int at = m_playing >= 0 ? m_playing : m_at;
        stopPlayer();
        m_at = at;
        startPlayer();
    }
    emit changed();
}

void ReadAloud::sample(const QString &voice, const QString &language)
{
    if (m_state != QLatin1String("off") && !m_sampling) return;   // not over a reading
    const QString id = voice.isEmpty() ? chosenVoice(language) : voice;
    if (id.isEmpty()) return;
    stopPlayer();
    m_sampling = true;
    m_voice = id;
    m_language = language;
    m_player = new QProcess(this);
    m_player->setStandardErrorFile(QProcess::nullDevice());
    connect(m_player, &QProcess::readyReadStandardOutput, this, &ReadAloud::readPlayer);
    connect(m_player, &QProcess::finished, this, &ReadAloud::playerGone);
    m_player->start(QString::fromLatin1(kPlayer), {QStringLiteral("--voice"), id});
}

void ReadAloud::openSettings()
{
    if (ShellController *c = ShellController::instance()) c->openSettingsPage(QStringLiteral("voice"));
}

int ReadAloud::secondsLeft() const
{
    if (m_sentences.isEmpty()) return 0;
    const int from = m_sentences.at(std::clamp(m_at, 0, int(m_sentences.size()) - 1)).start;
    return int(std::lround((m_sentences.constLast().end - from) * m_secondsPerChar));
}

double ReadAloud::progress() const
{
    if (m_sentences.isEmpty()) return 0;
    const double all = m_sentences.constLast().end - m_sentences.constFirst().start;
    return all > 0 ? (m_sentences.at(std::clamp(m_at, 0, int(m_sentences.size()) - 1)).start - m_sentences.constFirst().start) / all : 0;
}

QString ReadAloud::saying() const
{
    if (m_playing < 0 || m_playing >= m_sentences.size()) return QString();
    const Sentence &x = m_sentences.at(m_playing);
    return m_text.mid(x.start, x.end - x.start);
}
