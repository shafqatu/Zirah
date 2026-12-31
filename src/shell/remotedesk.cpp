#include "remotedesk.h"

#include "remotefonts.h"
#include "remotesound.h"
#include "shell.h"
#include "typing.h"
#include "wayfire.h"

#include <QHash>
#include <QJsonDocument>
#include <QTimer>

#include <sys/socket.h>

namespace RemoteDesk
{
namespace
{
// Connections whose keyboard the input plugin was told is a Mac's: their programs
QHash<QString, qint64> &macs()
{
    static QHash<QString, qint64> m;
    return m;
}
}

Answer answerTo(const QString &id, std::function<int(const QString &)> control)
{
    return [id, control](const char *kind, const QJsonObject &body) {
        const int fd = control(id);
        if (fd < 0) return;
        const QByteArray m = QByteArray(kind) + ' ' + QJsonDocument(body).toJson(QJsonDocument::Compact);
        ::send(fd, m.constData(), size_t(m.size()), MSG_NOSIGNAL | MSG_DONTWAIT);
    };
}

void fromScreen(const QString &id, bool using_, const QByteArray &kind, const QJsonObject &body, const Answer &answer)
{
    if (kind == "text") {
        // Text the app computer's input method composed (Chinese, Japanese,
        // Korean, emoji). Typing::commit never types into a password box and
        // only where a text box has the focus; never while the screen is locked
        const QString text = body.value(QLatin1String("text")).toString();
        if (using_ && !Typing::locked() && !text.isEmpty() && text.size() <= 1024) {
            if (Typing *t = Typing::instance()) t->commit(text);
            RemoteFonts::instance()->came(id, text);   // (letters with no font here: offered once, remotefonts.h)
        }
        // (always answered: the keys that came after it wait for this)
        answer("typed", QJsonObject{{QStringLiteral("n"), body.value(QLatin1String("n")).toInt()}});
    } else if (kind == "ask" && body.value(QLatin1String("what")).toString() == QLatin1String("mic")) {
        // The app's microphone here, asked from its bar (remotesound.h): on only
        // in see and use, not while this Zirah is locked; off whenever
        RemoteSound::instance()->ask(id, body.value(QLatin1String("on")).toBool(), using_);
    } else if (kind == "ask") {
        // Ctrl+Alt+Del, or the app's bar: the lock and power menu, as the top bar's button opens it
        if (!using_ || Typing::locked() || body.value(QLatin1String("what")).toString() != QLatin1String("power")) return;
        ShellController *c = ShellController::instance();
        if (c && c->openPanel() != QLatin1String("power")) c->togglePanel(QStringLiteral("power"));
    }
}

namespace
{
void macKeys(const QString &id, qint64 pid, const Answer &answer, int tries)
{
    ShellController *c = ShellController::instance();
    if (!c || !c->ipc() || macs().value(id) != pid) return;
    c->ipc()->call(QStringLiteral("zirah-input/remote"), QJsonObject{{QStringLiteral("pid"), pid}, {QStringLiteral("mac"), true}},
                   [id, pid, answer, tries](const QJsonObject &r) {
                       if (macs().value(id) != pid) return;
                       const int found = r.value(QLatin1String("found")).toInt(r.value(QLatin1String("result")).toObject().value(QLatin1String("found")).toInt());
                       if (found > 0) answer("mac-keys", QJsonObject{{QStringLiteral("on"), true}});
                       // (its keyboard not there yet: once more, a moment later)
                       else if (tries > 1) QTimer::singleShot(400, [id, pid, answer, tries] { macKeys(id, pid, answer, tries - 1); });
                   });
}
}

void live(const QString &id, qint64 pid, const QString &system, const QStringList &desk, const Answer &answer)
{
    RemoteFonts::instance()->working(id, true);
    // An app on a Mac that says so (an older one sends ⌘ as Super): its
    // keyboard is a Mac keyboard here (⌘ as on a Mac, src/input-plugin), and
    // once the plugin has it, the compositor keeps its modifiers instead of
    // the screen's program
    if (pid <= 1 || system != QLatin1String("Mac") || !desk.contains(QLatin1String("mac-keys"))) return;
    macs().insert(id, pid);
    macKeys(id, pid, answer, 3);
}

void ended(const QString &id)
{
    RemoteFonts::instance()->working(id, false);
    const qint64 pid = macs().take(id);
    if (pid <= 1) return;
    ShellController *c = ShellController::instance();
    if (c && c->ipc()) c->ipc()->call(QStringLiteral("zirah-input/remote"), QJsonObject{{QStringLiteral("pid"), pid}, {QStringLiteral("mac"), false}});
}
}
