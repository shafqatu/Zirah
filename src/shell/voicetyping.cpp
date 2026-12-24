// SPDX-License-Identifier: GPL-3.0-or-later
#include "voicetyping.h"

#include "aiclient.h"
#include "clipwatch.h"
#include "dictationrules.h"
#include "friendhelp.h"
#include "shell.h"
#include "typing.h"
#include "wayfire.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QProcess>
#include <QQmlEngine>
#include <QRegularExpression>
#include <QThread>
#include <QTranslator>

namespace {

VoiceTyping *s_instance = nullptr;

const char *kListener = "/usr/libexec/zirah/zirah-captions-listen";
const char *kModels = "/var/lib/zirah-captions";
const char *kList = "/usr/share/zirah/captions/models.json";
constexpr uint kCtrl = 0xffe3;     // Control_L (Control_R counts as the same)
constexpr uint kEscape = 0xff1b;

// The languages voice typing offers: Zirah's own, as Whisper knows them.
// Pashto isn't offered (Whisper's Pashto is too poor to type with).
struct Lang {
    const char *code;     // Zirah's (region.languages)
    const char *whisper;  // Whisper's
    bool rough;           // "may be rough": few hours of Whisper's training in it
};
const QList<Lang> &langs()
{
    static const QList<Lang> list{
        {"en", "en", false}, {"ur", "ur", false}, {"ar", "ar", false}, {"hi", "hi", false}, {"zh_CN", "zh", false},
        {"de", "de", false}, {"fr", "fr", false}, {"es", "es", false}, {"it", "it", false}, {"pt", "pt", false},
        {"pt_BR", "pt", false}, {"nl", "nl", false}, {"sv", "sv", false}, {"da", "da", false}, {"nb", "no", false},
        {"fi", "fi", false}, {"pl", "pl", false}, {"cs", "cs", false}, {"sk", "sk", false}, {"hu", "hu", false},
        {"ro", "ro", false}, {"hr", "hr", false}, {"sl", "sl", false}, {"et", "et", false}, {"lv", "lv", false},
        {"lt", "lt", true}, {"tr", "tr", false}, {"id", "id", false}, {"ms", "ms", false}, {"vi", "vi", false},
        {"fil", "tl", false}, {"sw", "sw", true}, {"af", "af", true}, {"ca", "ca", false},
    };
    return list;
}

const Lang *langFor(const QString &code)
{
    for (const Lang &l : langs())
        if (code == QLatin1String(l.code)) return &l;
    // en_GB → en, de_AT → de; pt_BR stays itself
    const QString first = code.section(QLatin1Char('_'), 0, 0);
    for (const Lang &l : langs())
        if (first == QLatin1String(l.code)) return &l;
    return nullptr;
}

QString nameOf(const QString &code)
{
    const QLocale l(code == QLatin1String("fil") ? QStringLiteral("fil_PH") : code);
    QString n = l.nativeLanguageName();
    if (code == QLatin1String("pt_BR")) n = l.nativeLanguageName() + QStringLiteral(" (") + l.nativeTerritoryName() + QLatin1Char(')');
    // (Qt names "en" after its first country, "American English": every English is English here)
    if (code == QLatin1String("en")) n = QStringLiteral("English");
    if (n.isEmpty()) n = code;
    return n.left(1).toUpper() + n.mid(1);
}

QString shortOf(const QString &code)
{
    return code == QLatin1String("fil") ? QStringLiteral("FIL") : code.left(2).toUpper();
}

// id → bytes, from the list that ships in /usr
QHash<QString, QJsonObject> listedModels()
{
    static QHash<QString, QJsonObject> models;
    if (models.isEmpty()) {
        QFile f(QString::fromLatin1(kList));
        if (f.open(QIODevice::ReadOnly))
            for (const QJsonValue &v : QJsonDocument::fromJson(f.readAll()).object().value(QLatin1String("models")).toArray())
                models.insert(v.toObject().value(QLatin1String("id")).toString(), v.toObject());
    }
    return models;
}

double memoryGB()
{
    QFile f(QStringLiteral("/proc/meminfo"));
    if (!f.open(QIODevice::ReadOnly)) return 0;
    static const QRegularExpression total(QStringLiteral("^MemTotal:\\s+(\\d+) kB"), QRegularExpression::MultilineOption);
    const auto m = total.match(QString::fromLatin1(f.readAll()));
    return m.hasMatch() ? m.captured(1).toDouble() / 1048576.0 : 0;
}

// A terminal (Zirah Terminal, or one in a box): Enter is never pressed there
bool terminalApp(const QString &appId, const QString &purpose)
{
    if (purpose == QLatin1String("terminal")) return true;
    static const QRegularExpression term(QStringLiteral("terminal|konsole|alacritty|kitty|xterm|tilix|terminator|wezterm|foot|urxvt"),
                                         QRegularExpression::CaseInsensitiveOption);
    return term.match(appId).hasMatch();
}

}   // namespace

VoiceTyping::VoiceTyping(QObject *parent) : QObject(parent), m_ipc(new WayfireIpc(this))
{
    s_instance = this;
    connect(m_ipc, &WayfireIpc::event, this, &VoiceTyping::onIpcEvent);
    // The compositor started again: it forgot the key monitor
    connect(m_ipc, &WayfireIpc::connectedChanged, this, [this] {
        if (m_ipc->connected()) sendKeyMonitor(true);
    });

    m_quiet.setSingleShot(true);
    m_quiet.setInterval(8000);
    connect(&m_quiet, &QTimer::timeout, this, [this] { if (!m_holdMode) stop(); });
    m_fade.setSingleShot(true);
    connect(&m_fade, &QTimer::timeout, this, [this] {
        if (m_kept || tidying()) { m_fade.start(); return; }
        dismiss();
    });
    // While listening: the lock screen came, the microphone went off in
    // Privacy, a friend started helping: it stops at once, and what is still
    // being said is thrown away
    m_watch.setInterval(1000);
    connect(&m_watch, &QTimer::timeout, this, [this] {
        if (m_listener && Typing::locked()) cancel();
    });

    QTimer::singleShot(0, this, [this] {
        if (ShellController *c = ShellController::instance()) {
            connect(c, &ShellController::settingsChanged, this, &VoiceTyping::followPrefs);
            connect(c, &ShellController::windowsChanged, this, [this, c] {
                // Another window has the keyboard: what's still heard isn't for it
                if (m_listener && !m_discard && c->focused().value(QStringLiteral("id"), -1).toInt() != m_window) cancel();
            });
        }
        if (Typing *t = Typing::instance()) {
            // The round's first words went in after a space (so Undo takes it too)
            connect(t, &Typing::spacedFirst, this, [this] { if (m_spacedAsked && m_lead.isEmpty()) m_lead = QStringLiteral(" "); });
            connect(t, &Typing::focusChanged, this, [this, t] {
                if (!m_listener || m_discard) return;
                // Into a password box: not another word, and the words being said go
                if (t->purpose() == QLatin1String("password")) { t->showSpoken({}); cancel(); return; }
                // Another text box (its program changed): what's heard isn't for it
                if (m_viaBox && t->textFocus() && !m_program.isEmpty() && t->focusProgram() != m_program) cancel();
            });
        }
        if (FriendHelp *f = FriendHelp::instance())
            connect(f, &FriendHelp::changed, this, [this, f] { if (f->live() && m_listener) cancel(); });
        followPrefs();
    });
}

VoiceTyping::~VoiceTyping()
{
    if (m_listener) {
        m_listener->disconnect(this);
        m_listener->kill();
        m_listener->waitForFinished(500);
    }
    if (s_instance == this) s_instance = nullptr;
}

VoiceTyping *VoiceTyping::instance()
{
    if (!s_instance) new VoiceTyping(nullptr);
    return s_instance;
}

VoiceTyping *VoiceTyping::create(QQmlEngine *, QJSEngine *)
{
    VoiceTyping *v = instance();
    QJSEngine::setObjectOwnership(v, QJSEngine::CppOwnership);
    return v;
}

// ---- Settings and keys ---------------------------------------------------------

void VoiceTyping::followPrefs()
{
    ShellController *c = ShellController::instance();
    if (!c) return;
    const QVariantMap p = c->prefs();
    m_holdMode = p.value(QStringLiteral("voice.hold")).toBool();
    // Ctrl twice, unless the person chose only a shortcut; never with sticky
    // keys on (pressing Ctrl twice locks Ctrl there)
    sendKeyMonitor();
    if (m_listener && !p.value(QStringLiteral("privacy.mic"), true).toBool()) cancel();
    emit changed();
}

void VoiceTyping::sendKeyMonitor(bool force)
{
    ShellController *c = ShellController::instance();
    const QVariantMap p = c ? c->prefs() : QVariantMap();
    const bool taps = p.value(QStringLiteral("voice.start")).toString() != QLatin1String("key") && !p.value(QStringLiteral("a11y.sticky")).toBool();
    const bool esc = m_listener != nullptr && m_state != QLatin1String("finishing");
    if (!force && taps == m_tapsOn && esc == m_escGrabbed) return;
    m_tapsOn = taps;
    m_escGrabbed = esc;
    m_ipc->call(QStringLiteral("zirah-a11y/key-monitor"),
                QJsonObject{{"id", "voice"},
                            {"taps", taps ? QJsonArray{double(kCtrl)} : QJsonArray()},
                            {"modifiers", QJsonArray()},
                            {"grabs", esc ? QJsonArray{QJsonArray{double(kEscape), 0.0}} : QJsonArray()}},
                [](const QJsonObject &r) {
                    if (r.contains(QLatin1String("error")))
                        qWarning("zirah-shell: voice typing's keys: %s", qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
                });
}

void VoiceTyping::onIpcEvent(const QString &name, const QJsonObject &d)
{
    if (d.value(QLatin1String("id")).toString() != QLatin1String("voice")) return;
    if (name == QLatin1String("zirah-a11y-tap")) {
        const QString kind = d.value(QLatin1String("kind")).toString();
        if (m_holdMode) {
            // Only while held: the second Ctrl held starts it, letting go stops it
            if (kind == QLatin1String("hold") && !m_listener) { m_held = true; start(); }
            else if (kind == QLatin1String("release") && m_held) { m_held = false; stop(); }
        } else if (kind == QLatin1String("double")) {
            toggle();
        }
    } else if (name == QLatin1String("zirah-a11y-key")) {
        // Esc (grabbed only while listening)
        if (!d.value(QLatin1String("released")).toBool() && uint(d.value(QLatin1String("keysym")).toDouble()) == kEscape) stop();
    }
}

// ---- Languages and models ------------------------------------------------------

QString VoiceTyping::language() const
{
    ShellController *c = ShellController::instance();
    const QVariantMap p = c ? c->prefs() : QVariantMap();
    const QString chosen = p.value(QStringLiteral("voice.language")).toString();
    if (!chosen.isEmpty() && langFor(chosen)) return QString::fromLatin1(langFor(chosen)->code);
    // The person's languages in order (Language & Region), the first offered
    QStringList theirs = p.value(QStringLiteral("region.languages")).toString().split(QLatin1Char(':'), Qt::SkipEmptyParts);
    theirs << QLocale::system().name();
    for (const QString &l : std::as_const(theirs))
        if (const Lang *x = langFor(l)) return QString::fromLatin1(x->code);
    return QStringLiteral("en");
}

QString VoiceTyping::languageName() const { return nameOf(language()); }
QString VoiceTyping::languageShort() const { return shortOf(language()); }
bool VoiceTyping::rough() const { const Lang *l = langFor(language()); return l && l->rough; }

QVariantList VoiceTyping::languages() const
{
    QVariantList out;
    for (const Lang &l : langs()) {
        const QString code = QString::fromLatin1(l.code);
        out.append(QVariantMap{{"code", code}, {"name", nameOf(code)}, {"short", shortOf(code)}, {"rough", l.rough}});
    }
    return out;
}

bool VoiceTyping::modelPresent(const QString &id)
{
    const qint64 want = qint64(listedModels().value(id).value(QLatin1String("bytes")).toDouble());
    return want > 0 && QFileInfo(QStringLiteral("%1/ggml-%2.bin").arg(QString::fromLatin1(kModels), id)).size() == want;
}

QString VoiceTyping::bestModel()
{
    const QJsonObject turbo = listedModels().value(QStringLiteral("large-v3-turbo-q5_0"));
    const int cores = QThread::idealThreadCount();
    if (!turbo.isEmpty() && cores >= turbo.value(QLatin1String("cores")).toInt(4) && memoryGB() >= turbo.value(QLatin1String("memoryGB")).toDouble(8) - 0.5)
        return QStringLiteral("large-v3-turbo-q5_0");
    return QStringLiteral("small-q5_1");
}

QString VoiceTyping::model() const
{
    ShellController *c = ShellController::instance();
    const QString chosen = c ? c->prefs().value(QStringLiteral("voice.model")).toString() : QString();
    QStringList order;
    if (!chosen.isEmpty() && chosen != QLatin1String("auto")) order << chosen;
    order << bestModel() << QStringLiteral("large-v3-turbo-q5_0") << QStringLiteral("small-q5_1") << QStringLiteral("base");
    // Base for English alone works too (live captions' download)
    if (language() == QLatin1String("en")) order << QStringLiteral("base.en");
    for (const QString &id : std::as_const(order))
        if (modelPresent(id)) return id;
    return {};
}

// ---- Listening -------------------------------------------------------------------

void VoiceTyping::toggle()
{
    if (m_listener && m_state != QLatin1String("finishing")) stop();
    else if (!m_listener) start();
}

bool VoiceTyping::refuseNow()
{
    ShellController *c = ShellController::instance();
    Typing *t = Typing::instance();
    // The lock screen: not a sound heard, nothing to show
    if (Typing::locked()) return true;
    if (c && !c->prefs().value(QStringLiteral("privacy.mic"), true).toBool()) { setState(QStringLiteral("refused"), QStringLiteral("mic-off")); return true; }
    if (FriendHelp *f = FriendHelp::instance(); f && f->live()) { setState(QStringLiteral("refused"), QStringLiteral("friend")); return true; }
    if (t && t->textFocus() && t->purpose() == QLatin1String("password")) { setState(QStringLiteral("refused"), QStringLiteral("password")); return true; }
    return false;
}

void VoiceTyping::start()
{
    if (m_listener) return;
    m_fade.stop();
    placeCard();
    // Never in password boxes, on the lock screen or while a friend helps:
    // the microphone isn't opened at all
    if (refuseNow()) { if (m_state == QLatin1String("refused")) fadeLater(); return; }
    const QString id = model();
    if (id.isEmpty()) { setState(QStringLiteral("needs-model")); fadeLater(); return; }

    ShellController *c = ShellController::instance();
    Typing *t = Typing::instance();
    const QVariantMap focused = c ? c->focused() : QVariantMap();
    if (!m_restart) {
        m_round.clear();
        m_typed.clear();
        m_lead.clear();
        m_spacedAsked = false;
        m_plain.clear();
        m_requests.clear();
        m_tidied = false;
        m_tidyId.clear();
        m_window = focused.value(QStringLiteral("id"), -1).toInt();
        m_target = focused.value(QStringLiteral("name")).toString();
        m_program = t && t->textFocus() ? t->focusProgram() : QString();
        m_viaBox = t && t->ready() && t->textFocus();
        m_terminal = terminalApp(focused.value(QStringLiteral("appId")).toString(), t ? t->purpose() : QString());
        // Tidied only when the professor has a model; otherwise the plain rules
        m_mode = c ? c->prefs().value(QStringLiteral("voice.typed"), QStringLiteral("commands")).toString() : QStringLiteral("commands");
        if (m_mode == QLatin1String("tidied")) {
            AiClient *ai = AiClient::instance();
            if (!ai || !ai->present() || ai->status().value(QStringLiteral("model")).toString().isEmpty()) m_mode = QStringLiteral("commands");
        }
    }
    m_restart = false;
    m_discard = false;
    m_live.clear();
    m_cardWords = !m_viaBox;
    m_words = m_viaBox ? QString() : m_round;
    m_level = 0;
    m_pending.clear();

    const Lang *lang = langFor(language());
    const QString whisper = id.endsWith(QLatin1String(".en")) ? QStringLiteral("en") : QString::fromLatin1(lang ? lang->whisper : "en");
    m_listener = new QProcess(this);
    m_listener->setProcessChannelMode(QProcess::SeparateChannels);
    connect(m_listener, &QProcess::readyReadStandardOutput, this, &VoiceTyping::readListener);
    connect(m_listener, &QProcess::finished, this, [this](int code, QProcess::ExitStatus) { listenerGone(code); });
    m_listener->start(QString::fromLatin1(kListener),
                      {QStringLiteral("--for"), QStringLiteral("voice"), QStringLiteral("--model"), id, QStringLiteral("--language"), whisper});
    m_watch.start();
    setState(QStringLiteral("starting"));
    sendKeyMonitor();
    emit wordsChanged();
    emit levelChanged();
}

void VoiceTyping::stop()
{
    if (!m_listener || m_state == QLatin1String("finishing")) return;
    m_quiet.stop();
    m_held = false;
    // The microphone goes off now; the engine still types what was said up to here
    m_listener->write("stop\n");
    m_listener->closeWriteChannel();
    setState(QStringLiteral("finishing"));
    sendKeyMonitor();
    // An engine that never answers: no longer than this
    QPointer<QProcess> p = m_listener;
    QTimer::singleShot(20000, this, [p] { if (p) p->kill(); });
}

// Stopped at once: nothing more is typed (the lock screen, a password box, another window)
void VoiceTyping::cancel()
{
    if (!m_listener) return;
    m_discard = true;
    m_restart = false;
    if (Typing *t = Typing::instance(); t && m_viaBox && !m_live.isEmpty()) t->showSpoken({});
    m_live.clear();
    QProcess *p = m_listener;
    p->terminate();
    if (!p->waitForFinished(1000)) p->kill();
}

void VoiceTyping::readListener()
{
    if (!m_listener) return;
    m_pending += m_listener->readAllStandardOutput();
    int nl;
    while ((nl = m_pending.indexOf('\n')) >= 0) {
        const QJsonObject o = QJsonDocument::fromJson(m_pending.left(nl)).object();
        m_pending.remove(0, nl + 1);
        if (o.contains(QLatin1String("level"))) {
            m_level = o.value(QLatin1String("level")).toDouble();
            emit levelChanged();
        } else if (o.contains(QLatin1String("ready"))) {
            if (m_state == QLatin1String("starting")) setState(QStringLiteral("listening"));
            m_quiet.start();
        } else if (o.contains(QLatin1String("talking"))) {
            if (o.value(QLatin1String("talking")).toBool()) m_quiet.stop();
            else if (m_state == QLatin1String("listening")) m_quiet.start();
        } else if (o.contains(QLatin1String("live"))) {
            if (!m_discard) showLive(o.value(QLatin1String("live")).toString());
        } else if (o.contains(QLatin1String("final"))) {
            if (!m_discard) heardFinal(o.value(QLatin1String("final")).toString());
        } else if (o.contains(QLatin1String("error"))) {
            m_why = o.value(QLatin1String("error")).toString();
        }
    }
}

void VoiceTyping::listenerGone(int code)
{
    QProcess *p = m_listener;
    m_listener = nullptr;
    m_watch.stop();
    m_quiet.stop();
    if (p) {
        const QByteArray err = p->readAllStandardError().trimmed();
        if (!err.isEmpty()) qWarning("zirah-shell: voice typing: %s", err.constData());
        p->deleteLater();
    }
    m_level = 0;
    emit levelChanged();
    sendKeyMonitor();
    if (m_restart) { start(); return; }
    if (m_state != QLatin1String("finishing") && !m_discard && code != 0 && m_round.isEmpty()) {
        setState(QStringLiteral("error"), m_why.isEmpty() ? tr("Voice typing stopped (%1).").arg(code) : m_why);
        fadeLater();
        return;
    }
    finished();
}

// ---- Typing ----------------------------------------------------------------------

QString VoiceTyping::rulesWord(const char *source, const char *comment)
{
    const QString lang = language();
    if (lang == QLatin1String("en")) return QString::fromUtf8(source);
    QStringList tries{lang};
    if (lang.contains(QLatin1Char('_'))) tries << lang.section(QLatin1Char('_'), 0, 0);
    for (const QString &l : std::as_const(tries)) {
        if (!m_rulesWords.contains(l)) {
            auto t = std::make_shared<QTranslator>();
            m_rulesWords.insert(l, t->load(QStringLiteral("/usr/share/zirah/translations/zirah_%1.qm").arg(l)) ? t : nullptr);
        }
        if (const auto &t = m_rulesWords.value(l)) {
            const QString w = t->translate("VoiceTyping", source, comment);
            if (!w.isEmpty()) return w;
        }
    }
    // Not in this language yet: no commands, Whisper's own punctuation
    return {};
}

void VoiceTyping::showLive(const QString &live)
{
    m_live = live;
    const QString sep = !m_round.isEmpty() && !m_round.back().isSpace() && !live.isEmpty() ? QStringLiteral(" ") : QString();
    Typing *t = Typing::instance();
    if (m_viaBox && t && t->showSpoken(sep + live)) {
        if (m_cardWords) { m_cardWords = false; emit changed(); }
    } else {
        // The box can't show them: the card does
        m_words = m_round + sep + live;
        if (!m_cardWords) { m_cardWords = true; emit changed(); }
        emit wordsChanged();
    }
}

void VoiceTyping::heardFinal(const QString &text)
{
    using Dictation::Mode;
    const Mode mode = m_mode == QLatin1String("heard") ? Mode::AsHeard : m_mode == QLatin1String("tidied") ? Mode::Tidied : Mode::Commands;
    const Dictation::Step step = Dictation::apply(m_round, text, mode, m_terminal,
                                                  [this](const char *s, const char *c) { return rulesWord(s, c); });
    if (!step.request.isEmpty() && !m_requests.contains(step.request)) m_requests << step.request;
    m_live.clear();
    m_round = step.text;
    if (m_viaBox) typeNow(m_round);
    else { m_words = m_round; emit wordsChanged(); }
    emit changed();
}

// The text box gets the round as it is now: what changed at its end is
// taken back, the rest typed
void VoiceTyping::typeNow(const QString &round)
{
    Typing *t = Typing::instance();
    if (!t) return;
    qsizetype same = 0;
    while (same < m_typed.size() && same < round.size() && m_typed.at(same) == round.at(same)) ++same;
    const QString gone = m_typed.mid(same);
    const QString add = round.mid(same);
    m_typed = round;
    if (gone.isEmpty()) {
        if (add.isEmpty()) t->showSpoken({});
        // (a round's first words after a word already there get a space)
        else if (same == 0 && m_lead.isEmpty() && !m_spacedAsked) { m_spacedAsked = true; t->commitSpaced(add); }
        else t->commit(add);
        return;
    }
    // "Scratch that": the end of what was typed goes, then the rest comes
    t->showSpoken({});
    QPointer<Typing> tp = t;
    t->takeBack(gone, true, [tp, add](bool) {
        if (tp && !add.isEmpty()) tp->commit(add);
    });
}

void VoiceTyping::finished()
{
    Typing *t = Typing::instance();
    if (t && m_viaBox && !m_discard) t->showSpoken({});
    if (m_discard) {
        // Stopped for a password box, the lock screen, another window: nothing more
        m_live.clear();
        setState(m_round.isEmpty() ? QStringLiteral("off") : QStringLiteral("done"));
        if (!m_round.isEmpty()) fadeLater();
        return;
    }
    // No text box took them as they came: pasted now, by the clipboard
    // (the copy that was there comes back after)
    if (!m_viaBox && !m_round.isEmpty() && t) {
        QString text = m_round;
        while (text.endsWith(QLatin1Char('\n'))) text.chop(1);
        if (m_terminal) text.replace(QLatin1Char('\n'), QLatin1Char(' '));
        if (ClipboardWatch *watch = ClipboardWatch::instance(); watch && t->purpose() != QLatin1String("password")) {
            const QHash<QString, QByteArray> before = watch->lastData();
            watch->setText(text, QStringLiteral("voice"));
            t->pasteKeys(150);
            if (!before.isEmpty())
                QTimer::singleShot(1500, watch, [watch, before] { watch->setData(before, QStringLiteral("restore")); });
            m_typed = text;
        }
    }
    m_cardWords = false;
    m_words.clear();
    emit wordsChanged();
    if (m_round.isEmpty()) {
        // Nothing heard: the card goes at once
        setState(QStringLiteral("off"));
        return;
    }
    setState(QStringLiteral("done"));
    if (m_mode == QLatin1String("tidied")) tidy();
    fadeLater();
}

// Tidied: the professor's version, swapped in for the plain one
void VoiceTyping::tidy()
{
    AiClient *ai = AiClient::instance();
    if (!ai || m_typed.trimmed().isEmpty()) return;
    QString ask = QStringLiteral("Tidy the text below.");
    if (m_requests.contains(QLatin1String("shorter"))) ask += QStringLiteral(" Make it shorter.");
    if (m_requests.contains(QLatin1String("polite"))) ask += QStringLiteral(" Make it more polite.");
    if (m_requests.contains(QLatin1String("list"))) ask += QStringLiteral(" Write it as a list.");
    const QString text = m_typed;
    m_tidyId = ai->ask({{"source", QStringLiteral("Zirah voice typing")}, {"kind", QStringLiteral("dictation")}, {"purpose", QStringLiteral("dictation-tidy")},
                        {"messages", QVariantList{QVariantMap{{"role", "user"}, {"content", ask + QStringLiteral("\n<text>\n") + text + QStringLiteral("\n</text>")}}}}});
    const QString id = m_tidyId;
    auto *done = new QMetaObject::Connection;
    auto *failed = new QMetaObject::Connection;
    const auto drop = [done, failed] {
        QObject::disconnect(*done);
        QObject::disconnect(*failed);
        delete done;
        delete failed;
    };
    *done = connect(ai, &AiClient::done, this, [this, id, text, drop](const QString &got, const QVariantMap &r) {
        if (got != id) return;
        drop();
        m_tidyId.clear();
        const QString better = r.value(QStringLiteral("text")).toString().trimmed();
        Typing *t = Typing::instance();
        // Swapped only if the box still holds the plain text where it was typed
        if (t && !better.isEmpty() && better != text && m_typed == text && sameBox()) {
            QPointer<VoiceTyping> me = this;
            t->takeBack(text, true, [me, better, text](bool ok) {
                if (!me || !ok) { if (me) emit me->changed(); return; }
                Typing *tt = Typing::instance();
                if (!tt) return;
                tt->commit(better);
                me->m_plain = text;
                me->m_typed = better;
                me->m_tidied = true;
                me->fadeLater();
                emit me->changed();
            });
        }
        emit changed();
    });
    *failed = connect(ai, &AiClient::failed, this, [this, id, drop](const QString &got, const QString &) {
        if (got != id) return;
        drop();
        m_tidyId.clear();
        emit changed();
    });
    emit changed();
}

bool VoiceTyping::sameBox() const
{
    ShellController *c = ShellController::instance();
    Typing *t = Typing::instance();
    if (!c || c->focused().value(QStringLiteral("id"), -1).toInt() != m_window) return false;
    if (m_viaBox && t && (!t->textFocus() || (!m_program.isEmpty() && t->focusProgram() != m_program))) return false;
    return true;
}

int VoiceTyping::count() const
{
    return Dictation::countWords(m_tidied ? m_typed : m_round);
}

bool VoiceTyping::canUndo() const
{
    return m_state == QLatin1String("done") && !m_typed.isEmpty() && sameBox();
}

void VoiceTyping::undo()
{
    if (!canUndo()) return;
    Typing *t = Typing::instance();
    if (!t) return;
    const QString out = m_typed;
    QPointer<VoiceTyping> me = this;
    if (m_tidied) {
        // After the professor's version: back to the plain one
        const QString plain = m_plain;
        t->takeBack(out, true, [me, plain](bool ok) {
            if (!me || !ok) return;
            if (Typing *tt = Typing::instance()) tt->commit(plain);
            me->m_typed = plain;
            me->m_tidied = false;
            me->m_plain.clear();
            me->fadeLater();
            emit me->changed();
        });
        return;
    }
    // (with the space that went in front of the round)
    t->takeBack(m_lead + out, true, [me](bool ok) {
        if (!me || !ok) return;
        me->m_typed.clear();
        me->m_lead.clear();
        me->m_round.clear();
        me->dismiss();
    });
}

// ---- The card ----------------------------------------------------------------------

void VoiceTyping::setState(const QString &state, const QString &why)
{
    if (state == m_state && why == m_why) return;
    m_state = state;
    m_why = why;
    emit changed();
}

void VoiceTyping::placeCard()
{
    // Beside the pointer (the text cursor isn't the shell's to know); the
    // card's QML keeps it on the screen
    m_ipc->call(QStringLiteral("zirah-a11y/pointer"), {}, [this](const QJsonObject &reply) {
        // (WayfireIpc hands the compositor's answer over as {"result": …})
        const QJsonObject r = reply.value(QLatin1String("result")).toObject();
        if (!r.contains(QLatin1String("x"))) return;
        m_at = QPoint(r.value(QLatin1String("x")).toInt(), r.value(QLatin1String("y")).toInt());
        emit changed();
    });
}

void VoiceTyping::setLanguage(const QString &code)
{
    const Lang *l = langFor(code);
    if (!l) return;
    if (ShellController *c = ShellController::instance()) c->setPref(QStringLiteral("voice.language"), QString::fromLatin1(l->code));
    emit changed();
    // Listening: again, in that language (what was said so far is typed first)
    if (m_listener && m_state != QLatin1String("finishing")) {
        m_restart = true;
        m_listener->write("stop\n");
        m_listener->closeWriteChannel();
    }
}

// "Done · N words" goes after 3 s; a card with a Settings button ("needs a
// listening model", "stopped") stays 10 s, time to read its two lines and press
// it; neither goes while the pointer is on it (keep)
void VoiceTyping::fadeLater()
{
    const bool button = m_state == QLatin1String("needs-model") || m_state == QLatin1String("error");
    m_fade.setInterval(button ? 10000 : 3000);
    m_fade.start();
}

void VoiceTyping::keep(bool on)
{
    m_kept = on;
    if (!on && (m_state == QLatin1String("done") || m_state == QLatin1String("refused") || m_state == QLatin1String("needs-model") ||
                m_state == QLatin1String("error")))
        fadeLater();
}

void VoiceTyping::dismiss()
{
    if (m_listener) return;
    m_fade.stop();
    m_kept = false;
    setState(QStringLiteral("off"));
}

void VoiceTyping::openSettings()
{
    dismiss();
    if (ShellController *c = ShellController::instance()) c->openSettingsPage(QStringLiteral("voice"));
}
