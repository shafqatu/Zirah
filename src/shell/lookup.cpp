#include "lookup.h"

#include "clipwatch.h"

#include <QClipboard>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJSEngine>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMimeData>
#include <QRegularExpression>

namespace
{
LookUpCard *s_instance = nullptr;

bool secret(const QMimeData *m)
{
    return m && (m->hasFormat(QStringLiteral("x-kde-passwordManagerHint")) || m->hasFormat(QStringLiteral("application/x-zirah-secret")));
}
}   // namespace

LookUpCard::LookUpCard(QObject *parent) : QObject(parent)
{
    s_instance = this;
    connect(&m_proc, &QProcess::finished, this, [this] {
        if (m_stopping) {
            m_stopping = false;
            return;
        }
        const QJsonObject o = QJsonDocument::fromJson(m_proc.readAllStandardOutput().left(1024 * 1024)).object();
        m_card = o.toVariantMap();
        m_state = QStringLiteral("done");
        emit changed();
    });
    connect(&m_proc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        m_card.clear();
        m_state = QStringLiteral("missing");
        emit changed();
    });
    connect(&m_say, &QProcess::stateChanged, this, &LookUpCard::sayingChanged);
}

LookUpCard *LookUpCard::instance()
{
    if (!s_instance) new LookUpCard(nullptr);
    return s_instance;
}

LookUpCard *LookUpCard::existing() { return s_instance; }

LookUpCard *LookUpCard::create(QQmlEngine *, QJSEngine *)
{
    LookUpCard *c = instance();
    QJSEngine::setObjectOwnership(c, QJSEngine::CppOwnership);
    return c;
}

QString LookUpCard::program()
{
    const QString env = qEnvironmentVariable("ZIRAH_DICTIONARY_LOOKUP");
    return env.isEmpty() ? QStringLiteral("/usr/libexec/zirah-dictionary-lookup") : env;
}

QString LookUpCard::wordIn(const QString &text)
{
    QString t = text.left(400).simplified();
    // Letters, digits, and the marks inside words (don't, well-known, e.g.)
    static const QRegularExpression edge(QStringLiteral("^[^\\p{L}\\p{N}]+|[^\\p{L}\\p{N}.]+$|\\.+$"));
    t.remove(edge);
    if (t.isEmpty()) return QString();
    QStringList words = t.split(u' ');
    // A phrase of up to three words is kept ("ice cream", "point of view");
    // more than that: the first word
    if (words.size() > 3) {
        QString first = words.first();
        first.remove(edge);
        return first.left(60);
    }
    return t.left(60);
}

void LookUpCard::stopReading()
{
    if (m_proc.state() == QProcess::NotRunning) return;
    m_stopping = true;
    m_proc.kill();
    if (m_proc.waitForFinished(500)) m_stopping = false;
}

void LookUpCard::show(const QString &word)
{
    stopReading();
    m_card.clear();
    m_word.clear();
    m_state.clear();
    m_wantSelection = word.trimmed().isEmpty();
    if (!m_open) {
        m_open = true;
        emit openChanged();
    }
    emit changed();
    if (!m_wantSelection) lookUp(word);
}

void LookUpCard::close()
{
    if (!m_open) return;
    m_open = false;
    m_wantSelection = false;
    stopReading();
    m_say.kill();
    emit openChanged();
}

void LookUpCard::takeSelection()
{
    if (!m_wantSelection) return;
    m_wantSelection = false;
    QClipboard *cb = QGuiApplication::clipboard();
    QString text;
    if (cb->supportsSelection() && !secret(cb->mimeData(QClipboard::Selection))) text = cb->text(QClipboard::Selection);
    if (wordIn(text).isEmpty() && !secret(cb->mimeData(QClipboard::Clipboard))) text = cb->text(QClipboard::Clipboard);
    const QString w = wordIn(text);
    if (w.isEmpty()) {
        m_state = QStringLiteral("nothing");
        emit changed();
        return;
    }
    lookUp(w);
}

void LookUpCard::lookUp(const QString &word)
{
    const QString w = wordIn(word);
    if (w.isEmpty()) return;
    m_wantSelection = false;
    m_word = w;
    m_card.clear();
    if (!QFileInfo(program()).isExecutable()) {
        m_state = QStringLiteral("missing");
        emit changed();
        return;
    }
    stopReading();
    m_state = QStringLiteral("reading");
    emit changed();
    m_proc.start(program(), {QStringLiteral("--card"), w});
}

void LookUpCard::say()
{
    const QString w = m_card.value("word").toString();
    if (w.isEmpty() || !m_card.value("speech").toBool()) return;
    m_say.kill();
    m_say.waitForFinished(200);
    m_say.start(program(), {QStringLiteral("--say"), w});
}

void LookUpCard::copy(const QString &text)
{
    if (text.isEmpty()) return;
    if (ClipboardWatch *w = ClipboardWatch::instance(); w && w->ready()) w->setText(text, QStringLiteral("dictionary"));
    else QGuiApplication::clipboard()->setText(text);
}
