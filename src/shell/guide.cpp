#include "guide.h"
#include "homefolders.h"
#include "language.h"
#include "shell.h"

#include "helpmark.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMouseEvent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>

static Guide *s_guide = nullptr;

static QString markPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/zirah/mark.json");
}

Guide::Guide(QObject *parent) : QObject(parent)
{
    s_guide = this;
    // One a shell that stopped left behind
    QFile::remove(markPath());
    m_renew.setInterval(60 * 1000);
    connect(&m_renew, &QTimer::timeout, this, [this] { write(); });
    qGuiApp->installEventFilter(this);
}

Guide::~Guide()
{
    if (!m_app.isEmpty()) QFile::remove(markPath());
    if (s_guide == this) s_guide = nullptr;
}

Guide *Guide::instance() { return s_guide; }

Guide *Guide::create(QQmlEngine *, QJSEngine *)
{
    if (!s_guide) new Guide(qApp);
    QJSEngine::setObjectOwnership(s_guide, QJSEngine::CppOwnership);
    return s_guide;
}

void Guide::markInApp(const QString &app, const QStringList &find)
{
    if (app == m_app && find == m_find) return;
    m_item = nullptr;
    m_app = app;
    m_find = find;
    ++m_n;
    if (!m_placed.isEmpty()) { m_placed.clear(); emit placedChanged(); }
    write();
    m_renew.start();
}

void Guide::write()
{
    if (m_app.isEmpty()) return;
    const QString path = markPath();
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(QJsonObject{{"app", m_app}, {"find", QJsonArray::fromStringList(m_find)}, {"n", m_n},
                                      {"until", double(QDateTime::currentSecsSinceEpoch() + 150)}}).toJson(QJsonDocument::Compact));
    f.commit();
}

void Guide::listen(QQuickItem *item) { m_item = item; }

void Guide::clear()
{
    m_item = nullptr;
    m_renew.stop();
    if (m_app.isEmpty()) return;
    m_app.clear();
    m_find.clear();
    if (!m_placed.isEmpty()) { m_placed.clear(); emit placedChanged(); }
    QFile::remove(markPath());
}

QQuickItem *Guide::find(QObject *window, const QStringList &words) const
{
    auto *w = qobject_cast<QQuickWindow *>(window);
    return w ? zirah::HelpMark::find(w, words) : nullptr;
}

// ---- the home folders' names after a language change (homefolders.h) ----
QVariantList Guide::foldersToRename() const
{
    QVariantList out;
    for (const homefolders::Folder &f : homefolders::outOfLanguage())
        out << QVariantMap{{"key", f.key}, {"from", f.from}, {"to", f.to}};
    return out;
}

QVariantMap Guide::renameFolders()
{
    // (worked out again here: what's renamed is never what QML says)
    QMap<QString, QString> moves;
    const QStringList stayed = homefolders::rename(homefolders::outOfLanguage(), &moves);
    QVariantMap moved;
    for (auto it = moves.cbegin(); it != moves.cend(); ++it) moved.insert(it.key(), it.value());
    return {{"stayed", stayed}, {"moved", moved}};
}

void Guide::keepFolderNames() { homefolders::keep(); }

QString Guide::listComma() const
{
    // (Qt's list of three, from the language's own rules: what stands between the first two)
    const QString s = QLocale(zirah::language::current()).createSeparatedList({QStringLiteral("\x01"), QStringLiteral("\x02"), QStringLiteral("\x03")});
    const qsizetype a = s.indexOf(u'\x01'), b = s.indexOf(u'\x02');
    return a >= 0 && b > a + 1 ? s.mid(a + 1, b - a - 1) : QStringLiteral(", ");
}

void Guide::openHelp(const QString &about)
{
    if (!zirah::plausibleHelpAbout(about)) return;
    if (ShellController *s = ShellController::instance()) {
        s->closePanels();
        s->launchArgs(QStringLiteral("org.zirah.Help"), about.isEmpty() ? QStringList{} : QStringList{QStringLiteral("--for"), about});
    }
}

void Guide::showPage(const QString &page, int step)
{
    // Only the name of a page: GuideHost.qml looks it up in Help's own list
    static const QRegularExpression id(QStringLiteral("^[a-z0-9-]{1,40}$"));
    if (id.match(page).hasMatch()) emit showRequested(page, qBound(0, step, 9));
}

void Guide::markPlaced(int n, const QRect &at)
{
    if (m_app.isEmpty() || n != m_n) return;
    m_placed = at.isEmpty() ? QVariantMap{} : QVariantMap{{"app", m_app}, {"x", at.x()}, {"y", at.y()}, {"width", at.width()}, {"height", at.height()}};
    emit placedChanged();
}

void Guide::markPressed(int n)
{
    if (!m_app.isEmpty() && n == m_n) emit pressed();
}

bool Guide::eventFilter(QObject *object, QEvent *e)
{
    if (e->type() == QEvent::MouseButtonRelease && m_item && object == m_item->window()) {
        const QPointF at = static_cast<QMouseEvent *>(e)->position();
        // (after the press has done what it does)
        if (m_item->mapRectToScene(QRectF(0, 0, m_item->width(), m_item->height())).contains(at))
            QTimer::singleShot(0, this, [this] { emit pressed(); });
    } else if (e->type() == QEvent::KeyPress) {
        // F1 with one of the shell's own panels in front, or on the empty desktop
        auto *k = static_cast<QKeyEvent *>(e);
        if (k->key() == Qt::Key_F1 && k->modifiers() == Qt::NoModifier && !k->isAutoRepeat() && qobject_cast<QWindow *>(object)) {
            openHelp(QString());
            return true;
        }
    }
    return QObject::eventFilter(object, e);
}
