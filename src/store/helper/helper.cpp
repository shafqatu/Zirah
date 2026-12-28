// zirah-store-helper and zirah-store-admin: Zirah Store's root helpers.
// Flatpak's own system helper would ask polkit with Flatpak's actions (which
// Debian lets the sudo group pass without a password, and Zirah makes ask:
// 10-zirah-flatpak.rules). The store instead runs these through pkexec with
// its own actions, and the helper checks the rule itself:
//
//   zirah-store-helper (org.zirah.store.install: the person at the computer, no password)
//     install REF           a checked app: only from the remote "flathub", which
//                           Flatpak itself limits to Flathub's verified subset
//     update [APPID…]       apps and runtimes with updates (all when none named;
//                           apps kept at a version are left alone unless named)
//     goback APPID          the version before the last update, kept there
//     release APPID         stop keeping APPID at a version, and update it
//     backto APPID COMMIT [--skip]
//                           any version this computer had, as history.json has
//                           it (the diary's "Put it back", src/diary): older or
//                           newer. --skip: the version it leaves isn't taken
//                           again, the next one is
//     refresh               the apps' list and AppStream data
//     autoupdate on|off     updates by themselves (for everyone)
//     browser APPID         one of the browsers Zirah offers (Control Panel ›
//                           Browser, Welcome; src/common/browsers.h): Chrome, Edge,
//                           Brave or Chromium, and nothing else. A checked one
//                           (Brave) comes from "flathub"; the others, packaged
//                           by volunteers, from "flathub-community", which this
//                           adds if needed without listing its apps in the store
//                           (as the community switch leaves it when it's turned
//                           off with community apps installed). A pipe on
//                           standard input that closes (zirah-browser's Stop)
//                           stops the download.
//     auto                  the timer's run (root only, never through pkexec)
//   --watch-stdin (before the command; Zirah Store's): stop when standard
//   input closes, which the caller holds open while it wants the work done
//   zirah-store-admin (org.zirah.store.admin: the administrator's password, every time)
//     install REF [REMOTE]  any app from flathub or flathub-community
//     game APPID            Steam (Store › Games' "Get Steam"), and nothing else:
//                           from "flathub-community" the way browser takes
//                           Chrome, without listing the community apps
//     remove APPID          gone for every account, with runtimes nothing needs any more
//     community on|off      the community apps' remote
//     …and everything the helper does.
//
//   zirah-store-helper --user (not root, not through pkexec: the person's own
//   user installation, ~/.local/share/flatpak; while this computer is lent,
//   src/lend, the borrower's store installs this way, into their own space)
//     install REF           a checked app, from their own "flathub" remote, which
//                           this sets up (or sets back) to Flathub's verified subset
//     update [APPID…]       their own apps and runtimes
//     remove APPID          one of their own apps
//   Nothing of the system installation, and no state files.
//
// Output: one JSON object per line on standard output, for the store:
//   {"progress":N,"step":i,"steps":n,"ref":"…","status":"…"}   while working
//   (with "total": the bytes to download, once known, and "done": the bytes so far)
//   {"done":true}  or  {"error":"…","code":"…"}                at the end
// Exit codes: 0 done, 1 failed, 2 refused (the rule), 3 wrong use, 4 stopped.
// State in /var/lib/zirah-store (readable by all): settings.json, history.json,
// held.json, status.json. One run at a time (/run/zirah-store.lock).
//
// Stopping: SIGTERM, SIGINT or SIGHUP; the caller going away (its death, as
// SIGTERM from the kernel for a run through pkexec or --user; nobody reading
// standard output any more; with --watch-stdin, standard input closing; for
// browser, a pipe on standard input closing). Run through pkexec it is root,
// so none of the caller's signals reach it, nor its unit's stop (which waited
// 90 s for it, "remains running after unit stopped"). What it does is then
// cancelled: Flatpak leaves the installation whole (a pull only adds
// objects, each step goes in by a rename) and the state files are written
// only for steps that finished. A step that doesn't hear the cancel ends
// with the helper 30 s later; a refresh's, 1 s later: its pull (most of its
// time, and it didn't hear the cancel: the Store's unit stopped at log out
// waited the whole 30 s for it, 27 Dec 2026) only adds whole objects to the
// repository, the app list goes in by a rename once it has all arrived, and
// nothing else is changed, so a refresh cut short loses only itself.

#include <flatpak.h>
#include <gio/gio.h>

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>

#include "powerstate.h"   // after GLib, which has a field called "signals"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <thread>
#include <cerrno>

namespace
{
#ifdef STORE_ADMIN
constexpr bool kAdmin = true;
#else
constexpr bool kAdmin = false;
#endif

const QString kState = QStringLiteral("/var/lib/zirah-store");
bool g_user = false;    // --user: the person's own installation (see the top)
const char *kChecked = "flathub";
const char *kCommunity = "flathub-community";
const char *kRepoFile = "/usr/share/zirah/store/flathub.flatpakrepo";

template <typename T> struct GFree
{
    void operator()(T *p) const { if (p) g_object_unref(p); }
};
template <typename T> using GPtr = std::unique_ptr<T, GFree<T>>;

// ---- stopping (see the top) -------------------------------------------------

GCancellable *g_stop = nullptr;    // cancelled to stop: passed to everything of Flatpak's that takes one
std::atomic<bool> g_stopping{false};
int g_wake[2] = {-1, -1};          // the signal handler's note to the watching thread
std::chrono::milliseconds g_grace{30000};   // how long a step may take to hear the stop (see the top)

bool stopped() { return g_stop && g_cancellable_is_cancelled(g_stop); }

void stopNow()   // (any thread)
{
    if (g_stopping.exchange(true)) return;
    g_cancellable_cancel(g_stop);
    std::thread([grace = g_grace] {
        std::this_thread::sleep_for(grace);
        std::_Exit(4);
    }).detach();
}

void onStopSignal(int)
{
    const int saved = errno;
    const char c = 's';
    if (g_wake[1] >= 0) (void)!::write(g_wake[1], &c, 1);
    errno = saved;
}

// (a handler, not SIG_IGN, which Flatpak's own child processes would inherit)
void onPipeSignal(int) {}

void watchForStop(bool watchStdin)
{
    if (::pipe2(g_wake, O_CLOEXEC) != 0) g_wake[0] = g_wake[1] = -1;
    struct sigaction sa{};
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;
    sa.sa_handler = onStopSignal;
    for (int sig : {SIGTERM, SIGINT, SIGHUP}) ::sigaction(sig, &sa, nullptr);
    sa.sa_handler = onPipeSignal;
    ::sigaction(SIGPIPE, &sa, nullptr);
    std::thread([watchStdin] {
        for (;;) {
            pollfd fds[2] = {{g_wake[0], POLLIN, 0}, {watchStdin ? 0 : -1, POLLIN, 0}};
            if (::poll(fds, 2, -1) < 0) {
                if (errno == EINTR) continue;
                return;
            }
            if (fds[0].revents) break;
            if (fds[1].revents) {
                char buf[256];
                const ssize_t n = ::read(0, buf, sizeof buf);
                if (n > 0 || (n < 0 && errno == EINTR)) continue;   // (what's written is ignored)
                break;                                              // closed
            }
        }
        stopNow();
    }).detach();
}

void say(const QJsonObject &o)
{
    const QByteArray line = QJsonDocument(o).toJson(QJsonDocument::Compact);
    std::fwrite(line.constData(), 1, size_t(line.size()), stdout);
    std::fputc('\n', stdout);
    // Nobody reads it any more: the caller went away
    if (std::fflush(stdout) != 0 && errno == EPIPE) stopNow();
}

int fail(const QString &why, const QString &code = QStringLiteral("failed"), int exit = 1)
{
    say({{"error", why}, {"code", code}});
    return exit;
}

int failStopped() { return fail(QStringLiteral("Stopped"), QStringLiteral("stopped"), 4); }

QString errText(GError *e) { return e ? QString::fromUtf8(e->message) : QStringLiteral("unknown error"); }

QJsonObject readJson(const QString &name)
{
    if (g_user) return {};   // (the state files are the system installation's)
    QFile f(kState + QLatin1Char('/') + name);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

void writeJson(const QString &name, const QJsonObject &o)
{
    if (g_user) return;
    QDir().mkpath(kState);
    ::chmod(QFile::encodeName(kState).constData(), 0755);
    QSaveFile f(kState + QLatin1Char('/') + name);
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther);
    f.commit();
}

bool validAppId(const QString &id)
{
    static const QRegularExpression re(QStringLiteral("^[A-Za-z_][A-Za-z0-9_-]*(\\.[A-Za-z0-9_-]+){2,}$"));
    return id.size() < 256 && re.match(id).hasMatch();
}

bool validRef(const QString &ref)
{
    static const QRegularExpression re(QStringLiteral("^app/[A-Za-z0-9_.-]+/[a-z0-9_]+/[A-Za-z0-9_.-]+$"));
    return ref.size() < 300 && re.match(ref).hasMatch() && validAppId(ref.section(QLatin1Char('/'), 1, 1));
}

// ---- the transaction, with progress lines ------------------------------------

struct Run
{
    int step = 0, steps = 1;
    int lastSaid = -1;
    QString current;
    QString error;
    QStringList allowedRemotes;      // empty: any
    QString refusal;                 // set by "ready" when an operation breaks the rule
    QList<QJsonObject> updatedApps;  // filled at "ready": what each app goes from
    double totalBytes = 0;           // to download, all operations (known at "ready")
    double doneBytes = 0;            // downloaded by the operations that finished
    double currentBytes = 0;         // the current operation's download
};

void onProgressChanged(FlatpakTransactionProgress *progress, gpointer data)
{
    auto *run = static_cast<Run *>(data);
    const int p = flatpak_transaction_progress_get_progress(progress);
    const int overall = int((run->step * 100.0 + p) / std::max(1, run->steps));
    if (overall == run->lastSaid) return;
    run->lastSaid = overall;
    const double transferred = double(flatpak_transaction_progress_get_bytes_transferred(progress));
    QJsonObject o{{"progress", overall}, {"step", run->step + 1}, {"steps", run->steps}, {"ref", run->current},
                  {"bytes", transferred}};
    if (run->totalBytes > 0) {
        o.insert(QStringLiteral("total"), run->totalBytes);
        o.insert(QStringLiteral("done"), std::min(run->totalBytes, run->doneBytes + std::min(transferred, run->currentBytes > 0 ? run->currentBytes : transferred)));
    }
    if (const char *s = flatpak_transaction_progress_get_status(progress)) o.insert(QStringLiteral("status"), QString::fromUtf8(s));
    say(o);
}

void onNewOperation(FlatpakTransaction *, FlatpakTransactionOperation *op, FlatpakTransactionProgress *progress, gpointer data)
{
    auto *run = static_cast<Run *>(data);
    run->current = QString::fromUtf8(flatpak_transaction_operation_get_ref(op));
    run->currentBytes = double(flatpak_transaction_operation_get_download_size(op));
    flatpak_transaction_progress_set_update_frequency(progress, 300);
    g_signal_connect(progress, "changed", G_CALLBACK(onProgressChanged), data);
    say({{"progress", int(run->step * 100.0 / std::max(1, run->steps))}, {"step", run->step + 1}, {"steps", run->steps},
         {"ref", run->current}, {"status", QStringLiteral("starting")}});
}

void onOperationDone(FlatpakTransaction *, FlatpakTransactionOperation *op, const char *, FlatpakTransactionResult, gpointer data)
{
    auto *run = static_cast<Run *>(data);
    ++run->step;
    run->doneBytes += double(flatpak_transaction_operation_get_download_size(op));
    run->currentBytes = 0;
}

gboolean onOperationError(FlatpakTransaction *, FlatpakTransactionOperation *op, GError *error, FlatpakTransactionErrorDetails, gpointer data)
{
    auto *run = static_cast<Run *>(data);
    // An app that is already there, or already up to date, isn't a failure
    if (g_error_matches(error, FLATPAK_ERROR, FLATPAK_ERROR_ALREADY_INSTALLED)) return TRUE;
    run->error = QStringLiteral("%1: %2").arg(QString::fromUtf8(flatpak_transaction_operation_get_ref(op)), errText(error));
    return FALSE;   // stop
}

// Never add another remote because a ref asked for it
gboolean onAddNewRemote(FlatpakTransaction *, FlatpakTransactionRemoteReason, const char *, const char *, const char *, gpointer)
{
    return FALSE;
}

// Before anything downloads: every operation must come from an allowed remote
gboolean onReady(FlatpakTransaction *transaction, gpointer data)
{
    auto *run = static_cast<Run *>(data);
    GList *ops = flatpak_transaction_get_operations(transaction);
    run->steps = std::max(1, int(g_list_length(ops)));
    GPtr<FlatpakInstallation> inst(flatpak_transaction_get_installation(transaction));   // transfer full
    for (GList *l = ops; l; l = l->next) {
        auto *op = FLATPAK_TRANSACTION_OPERATION(l->data);
        const FlatpakTransactionOperationType type = flatpak_transaction_operation_get_operation_type(op);
        const QString remote = QString::fromUtf8(flatpak_transaction_operation_get_remote(op));
        const QString ref = QString::fromUtf8(flatpak_transaction_operation_get_ref(op));
        if (type != FLATPAK_TRANSACTION_OPERATION_UNINSTALL) run->totalBytes += double(flatpak_transaction_operation_get_download_size(op));
        if (type != FLATPAK_TRANSACTION_OPERATION_UNINSTALL && !run->allowedRemotes.isEmpty() && !run->allowedRemotes.contains(remote)) {
            run->refusal = QStringLiteral("%1 would come from %2, which needs the administrator").arg(ref, remote);
        }
        if (type == FLATPAK_TRANSACTION_OPERATION_UPDATE && ref.startsWith(QLatin1String("app/")) && inst) {
            g_autoptr(GError) err = nullptr;
            GPtr<FlatpakRef> parsed(flatpak_ref_parse(ref.toUtf8().constData(), &err));
            if (!parsed) continue;
            GPtr<FlatpakInstalledRef> have(flatpak_installation_get_installed_ref(inst.get(), FLATPAK_REF_KIND_APP, flatpak_ref_get_name(parsed.get()),
                                                                                   flatpak_ref_get_arch(parsed.get()), flatpak_ref_get_branch(parsed.get()), nullptr, nullptr));
            if (!have) continue;
            const char *version = flatpak_installed_ref_get_appdata_version(have.get());
            run->updatedApps.append({{"app", QString::fromUtf8(flatpak_ref_get_name(parsed.get()))}, {"ref", ref},
                                     {"fromCommit", QString::fromUtf8(flatpak_ref_get_commit(FLATPAK_REF(have.get())))},
                                     {"fromVersion", version ? QString::fromUtf8(version) : QString()},
                                     {"toCommit", QString::fromUtf8(flatpak_transaction_operation_get_commit(op))},
                                     {"bytes", double(flatpak_transaction_operation_get_download_size(op))}});
        }
    }
    g_list_free_full(ops, g_object_unref);
    if (!run->refusal.isEmpty()) return FALSE;
    say({{"progress", 0}, {"step", 1}, {"steps", run->steps}, {"status", QStringLiteral("ready")}, {"total", run->totalBytes}, {"done", 0}});
    return TRUE;
}

FlatpakTransaction *newTransaction(FlatpakInstallation *inst, Run &run, GError **err)
{
    FlatpakTransaction *t = flatpak_transaction_new_for_installation(inst, nullptr, err);
    if (!t) return nullptr;
    flatpak_transaction_set_no_interaction(t, TRUE);
    flatpak_transaction_add_default_dependency_sources(t);
    g_signal_connect(t, "new-operation", G_CALLBACK(onNewOperation), &run);
    g_signal_connect(t, "operation-done", G_CALLBACK(onOperationDone), &run);
    g_signal_connect(t, "operation-error", G_CALLBACK(onOperationError), &run);
    g_signal_connect(t, "add-new-remote", G_CALLBACK(onAddNewRemote), &run);
    g_signal_connect(t, "ready", G_CALLBACK(onReady), &run);
    return t;
}

int runTransaction(FlatpakTransaction *t, Run &run)
{
    g_autoptr(GError) err = nullptr;
    if (flatpak_transaction_is_empty(t)) { say({{"done", true}, {"nothing", true}}); return 0; }
    const gboolean ok = flatpak_transaction_run(t, g_stop, &err);
    if (!run.refusal.isEmpty()) return fail(run.refusal, QStringLiteral("refused"), 2);
    if (!ok && stopped()) return failStopped();
    if (!ok) {
        if (g_error_matches(err, FLATPAK_ERROR, FLATPAK_ERROR_ABORTED) && !run.error.isEmpty()) return fail(run.error);
        if (g_error_matches(err, FLATPAK_ERROR, FLATPAK_ERROR_ALREADY_INSTALLED)) { say({{"done", true}}); return 0; }
        return fail(run.error.isEmpty() ? errText(err) : run.error);
    }
    return 0;
}

// ---- the state files ----------------------------------------------------------

QString arch() { return QString::fromUtf8(flatpak_get_default_arch()); }

FlatpakInstalledRef *installedApp(FlatpakInstallation *inst, const QString &id)
{
    return flatpak_installation_get_current_installed_app(inst, id.toUtf8().constData(), nullptr, nullptr);
}

void recordUpdates(FlatpakInstallation *inst, const QList<QJsonObject> &apps, const QString &kind)
{
    if (apps.isEmpty()) return;
    QJsonObject history = readJson(QStringLiteral("history.json"));
    QJsonObject status = readJson(QStringLiteral("status.json"));
    QJsonObject days = status.value(QStringLiteral("days")).toObject();
    const QString today = QDate::currentDate().toString(Qt::ISODate);
    for (QJsonObject e : apps) {
        const QString id = e.value(QStringLiteral("app")).toString();
        GPtr<FlatpakInstalledRef> now(installedApp(inst, id));
        if (!now) continue;
        const QString commit = QString::fromUtf8(flatpak_ref_get_commit(FLATPAK_REF(now.get())));
        if (commit == e.value(QStringLiteral("fromCommit")).toString()) continue;   // didn't change
        const char *v = flatpak_installed_ref_get_appdata_version(now.get());
        e.insert(QStringLiteral("toCommit"), commit);
        e.insert(QStringLiteral("toVersion"), v ? QString::fromUtf8(v) : QString());
        e.insert(QStringLiteral("when"), double(QDateTime::currentSecsSinceEpoch()));
        e.insert(QStringLiteral("kind"), kind);
        QJsonArray list = history.value(id).toArray();
        list.append(e);
        while (list.size() > 10) list.removeFirst();
        history.insert(id, list);
        if (kind != QLatin1String("back")) days.insert(today, days.value(today).toInt() + 1);
    }
    // Keep five weeks of the day counts
    const QString oldest = QDate::currentDate().addDays(-35).toString(Qt::ISODate);
    for (const QString &d : days.keys())
        if (d < oldest) days.remove(d);
    status.insert(QStringLiteral("days"), days);
    writeJson(QStringLiteral("history.json"), history);
    writeJson(QStringLiteral("status.json"), status);
}

QJsonObject held() { return readJson(QStringLiteral("held.json")); }

bool meteredNow(QString *name)
{
    QFile f(QStringLiteral("/run/zirah-net/network.json"));
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    if (name) *name = o.value(QStringLiteral("name")).toString();
    return o.value(QStringLiteral("metered")).toBool();
}

// ---- commands -------------------------------------------------------------------

QStringList enabledRemotes(FlatpakInstallation *inst, bool enumerableOnly)
{
    QStringList out;
    g_autoptr(GPtrArray) remotes = flatpak_installation_list_remotes(inst, nullptr, nullptr);
    if (!remotes) return out;
    for (guint i = 0; i < remotes->len; ++i) {
        auto *r = FLATPAK_REMOTE(g_ptr_array_index(remotes, i));
        if (flatpak_remote_get_disabled(r)) continue;
        if (enumerableOnly && flatpak_remote_get_noenumerate(r)) continue;
        const QString name = QString::fromUtf8(flatpak_remote_get_name(r));
        if (name == QLatin1String(kChecked) || name == QLatin1String(kCommunity)) out << name;
    }
    return out;
}

int cmdRefresh(FlatpakInstallation *inst)
{
    const QStringList remotes = enabledRemotes(inst, true);
    if (remotes.isEmpty()) return fail(QStringLiteral("Flathub isn’t set up yet (zirah-flathub.service)"), QStringLiteral("noremote"));
    int i = 0;
    for (const QString &r : remotes) {
        say({{"progress", i * 100 / int(remotes.size())}, {"status", QStringLiteral("refreshing %1").arg(r)}});
        g_autoptr(GError) err = nullptr;
        gboolean changed = FALSE;
        if (!flatpak_installation_update_appstream_full_sync(inst, r.toUtf8().constData(), nullptr, nullptr, nullptr, &changed, g_stop, &err))
            return stopped() ? failStopped() : fail(QStringLiteral("%1: %2").arg(r, errText(err)), QStringLiteral("network"));
        g_clear_error(&err);
        flatpak_installation_update_remote_sync(inst, r.toUtf8().constData(), g_stop, &err);   // the remote's own settings, best effort
        if (stopped()) return failStopped();   // (not counted as refreshed)
        ++i;
    }
    QJsonObject status = readJson(QStringLiteral("status.json"));
    status.insert(QStringLiteral("lastRefresh"), double(QDateTime::currentSecsSinceEpoch()));
    writeJson(QStringLiteral("status.json"), status);
    // Others' appstream folders must be readable by the store running as anyone
    say({{"done", true}});
    return 0;
}

int cmdInstall(FlatpakInstallation *inst, const QString &ref, QString remote)
{
    if (!validRef(ref)) return fail(QStringLiteral("not an app: %1").arg(ref), QStringLiteral("usage"), 3);
    if (remote.isEmpty()) remote = QString::fromLatin1(kChecked);
    if (remote != QLatin1String(kChecked) && remote != QLatin1String(kCommunity))
        return fail(QStringLiteral("Zirah Store installs only from Flathub"), QStringLiteral("refused"), 2);
    if (!kAdmin && remote != QLatin1String(kChecked))
        return fail(QStringLiteral("Community apps need the administrator"), QStringLiteral("refused"), 2);
    // The checked helper: the app must be in "flathub", which Flatpak limits to
    // Flathub's verified subset; a community app simply isn't there
    if (remote == QLatin1String(kChecked)) {
        g_autoptr(GError) err = nullptr;
        const QStringList parts = ref.split(QLatin1Char('/'));
        GPtr<FlatpakRemoteRef> found(flatpak_installation_fetch_remote_ref_sync(inst, kChecked, FLATPAK_REF_KIND_APP, parts.value(1).toUtf8().constData(),
                                                                                parts.value(2).toUtf8().constData(), parts.value(3).toUtf8().constData(), g_stop, &err));
        if (!found) {
            if (stopped()) return failStopped();
            if (g_error_matches(err, FLATPAK_ERROR, FLATPAK_ERROR_REF_NOT_FOUND))
                return fail(QStringLiteral("%1 isn’t from a checked publisher; community apps need the administrator").arg(parts.value(1)), QStringLiteral("refused"), 2);
            return fail(errText(err), QStringLiteral("network"));
        }
    }
    Run run;
    if (!kAdmin) run.allowedRemotes = {QString::fromLatin1(kChecked)};
    else run.allowedRemotes = {QString::fromLatin1(kChecked), QString::fromLatin1(kCommunity)};
    g_autoptr(GError) err = nullptr;
    GPtr<FlatpakTransaction> t(newTransaction(inst, run, &err));
    if (!t) return fail(errText(err));
    if (!flatpak_transaction_add_install(t.get(), remote.toUtf8().constData(), ref.toUtf8().constData(), nullptr, &err)) {
        if (g_error_matches(err, FLATPAK_ERROR, FLATPAK_ERROR_ALREADY_INSTALLED)) { say({{"done", true}}); return 0; }
        // Not in that remote: with "flathub" limited to the verified subset, a
        // community app simply isn't there
        return fail(remote == QLatin1String(kChecked) ? QStringLiteral("%1 isn’t a checked app").arg(ref) : errText(err),
                    remote == QLatin1String(kChecked) ? QStringLiteral("refused") : QStringLiteral("failed"), remote == QLatin1String(kChecked) ? 2 : 1);
    }
    const int rc = runTransaction(t.get(), run);
    if (rc != 0) return rc;
    QJsonObject history = readJson(QStringLiteral("history.json"));
    const QString id = ref.section(QLatin1Char('/'), 1, 1);
    GPtr<FlatpakInstalledRef> now(installedApp(inst, id));
    if (now) {
        QJsonArray list = history.value(id).toArray();
        const char *v = flatpak_installed_ref_get_appdata_version(now.get());
        list.append(QJsonObject{{"kind", QStringLiteral("install")}, {"when", double(QDateTime::currentSecsSinceEpoch())},
                                {"toCommit", QString::fromUtf8(flatpak_ref_get_commit(FLATPAK_REF(now.get())))},
                                {"toVersion", v ? QString::fromUtf8(v) : QString()}, {"remote", remote}});
        history.insert(id, list);
        writeJson(QStringLiteral("history.json"), history);
    }
    say({{"done", true}});
    return 0;
}

// ---- a browser (Control Panel › Browser, Welcome) -----------------------------

// The browsers Zirah offers (src/common/browsers.h), and only those: the
// person at the computer picks one of these by name, so the volunteers'
// packages of Chrome and Edge need no administrator, as checked apps don't
bool offeredBrowser(const QString &id)
{
    static const QStringList ids{QStringLiteral("com.google.Chrome"), QStringLiteral("com.microsoft.Edge"),
                                 QStringLiteral("com.brave.Browser"), QStringLiteral("org.chromium.Chromium")};
    return ids.contains(id);
}

// Steam (Store › Games, G1 on the Gaming board): Valve doesn't publish it on
// Flathub itself, so it isn't a checked app. Zirah knows this one by name: the
// administrator's password once (zirah-store-admin), and nothing else of the
// community remote shows. Heroic and Lutris are checked apps (the ordinary install).
bool offeredGame(const QString &id)
{
    return id == QLatin1String("com.valvesoftware.Steam");
}

// The community remote, there for installing by name but not listed in the
// store (its switch stays off), as cmdCommunity leaves it when switched off
// with community apps installed
QString communityForBrowsers(FlatpakInstallation *inst)
{
    GPtr<FlatpakRemote> remote(flatpak_installation_get_remote_by_name(inst, kCommunity, nullptr, nullptr));
    auto flatpak = [](const QStringList &args) {
        QProcess p;
        p.setProcessChannelMode(QProcess::MergedChannels);
        p.start(QStringLiteral("/usr/bin/flatpak"), args);
        p.waitForFinished(120000);
        return p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0 ? QString() : QString::fromUtf8(p.readAll()).trimmed();
    };
    if (!remote) {
        const QString e = flatpak({QStringLiteral("remote-add"), QStringLiteral("--system"), QStringLiteral("--if-not-exists"), QStringLiteral("--prio=0"),
                                   QStringLiteral("--no-enumerate"), QStringLiteral("--title=Flathub community apps"),
                                   QString::fromLatin1(kCommunity), QString::fromLatin1(kRepoFile)});
        if (!e.isEmpty()) return e;
    } else if (flatpak_remote_get_disabled(remote.get())) {
        const QString e = flatpak({QStringLiteral("remote-modify"), QStringLiteral("--system"), QStringLiteral("--enable"), QString::fromLatin1(kCommunity)});
        if (!e.isEmpty()) return e;
    }
    flatpak_installation_drop_caches(inst, nullptr, nullptr);
    return {};
}

// One app Zirah offers by name (a browser, Steam): from "flathub" when it's a
// checked app there, else from the community remote, quietly (not listed)
int installNamed(FlatpakInstallation *inst, const QString &id, const QString &by)
{
    const QString ref = QStringLiteral("app/%1/%2/stable").arg(id, arch());
    // Checked (Brave): from "flathub"; the others from the community remote
    QString remote = QString::fromLatin1(kChecked);
    {
        g_autoptr(GError) err = nullptr;
        GPtr<FlatpakRemoteRef> found(flatpak_installation_fetch_remote_ref_sync(inst, kChecked, FLATPAK_REF_KIND_APP, id.toUtf8().constData(),
                                                                                arch().toUtf8().constData(), "stable", g_stop, &err));
        if (!found) {
            if (stopped()) return failStopped();
            if (!g_error_matches(err, FLATPAK_ERROR, FLATPAK_ERROR_REF_NOT_FOUND)) return fail(errText(err), QStringLiteral("network"));
            const QString e = communityForBrowsers(inst);
            if (!e.isEmpty()) return fail(e);
            remote = QString::fromLatin1(kCommunity);
        }
    }
    // (Stop: zirah-browser closes the pipe on standard input, see main)
    Run run;
    run.allowedRemotes = {QString::fromLatin1(kChecked), QString::fromLatin1(kCommunity)};
    g_autoptr(GError) err = nullptr;
    GPtr<FlatpakTransaction> t(newTransaction(inst, run, &err));
    if (!t) return fail(errText(err));
    if (!flatpak_transaction_add_install(t.get(), remote.toUtf8().constData(), ref.toUtf8().constData(), nullptr, &err)) {
        if (g_error_matches(err, FLATPAK_ERROR, FLATPAK_ERROR_ALREADY_INSTALLED)) { say({{"done", true}}); return 0; }
        if (g_error_matches(err, FLATPAK_ERROR, FLATPAK_ERROR_REF_NOT_FOUND))
            return fail(QStringLiteral("%1 isn’t made for this computer’s kind of chip (%2)").arg(id, arch()), QStringLiteral("notforchip"));
        return fail(errText(err));
    }
    const int rc = runTransaction(t.get(), run);
    if (rc != 0) return rc;
    QJsonObject history = readJson(QStringLiteral("history.json"));
    GPtr<FlatpakInstalledRef> now(installedApp(inst, id));
    if (now) {
        QJsonArray list = history.value(id).toArray();
        const char *v = flatpak_installed_ref_get_appdata_version(now.get());
        list.append(QJsonObject{{"kind", QStringLiteral("install")}, {"when", double(QDateTime::currentSecsSinceEpoch())},
                                {"toCommit", QString::fromUtf8(flatpak_ref_get_commit(FLATPAK_REF(now.get())))},
                                {"toVersion", v ? QString::fromUtf8(v) : QString()}, {"remote", remote}, {"by", by}});
        history.insert(id, list);
        writeJson(QStringLiteral("history.json"), history);
    }
    say({{"done", true}});
    return 0;
}

int cmdBrowser(FlatpakInstallation *inst, const QString &id)
{
    if (!validAppId(id) || !offeredBrowser(id)) return fail(QStringLiteral("%1 isn’t one of the browsers Zirah offers").arg(id), QStringLiteral("refused"), 2);
    return installNamed(inst, id, QStringLiteral("browser"));
}

// Only the administrator's helper: Steam isn't a checked app
int cmdGame(FlatpakInstallation *inst, const QString &id)
{
    if (!kAdmin) return fail(QStringLiteral("Steam needs the administrator"), QStringLiteral("refused"), 2);
    if (!validAppId(id) || !offeredGame(id)) return fail(QStringLiteral("%1 isn’t one of the games apps Zirah offers by name").arg(id), QStringLiteral("refused"), 2);
    return installNamed(inst, id, QStringLiteral("game"));
}

int cmdUpdate(FlatpakInstallation *inst, const QStringList &named, const QString &kind = QStringLiteral("update"))
{
    for (const QString &id : named)
        if (!validAppId(id)) return fail(QStringLiteral("not an app: %1").arg(id), QStringLiteral("usage"), 3);
    const QJsonObject keep = held();
    g_autoptr(GError) err = nullptr;
    say({{"progress", 0}, {"status", QStringLiteral("checking")}});
    g_autoptr(GPtrArray) refs = flatpak_installation_list_installed_refs_for_update(inst, g_stop, &err);
    if (!refs) return stopped() ? failStopped() : fail(errText(err), QStringLiteral("network"));
    Run run;
    // Updates come from wherever each app came from; the checked-only rule is
    // about new apps. Nothing may come from a remote the store doesn't know.
    run.allowedRemotes = {QString::fromLatin1(kChecked), QString::fromLatin1(kCommunity)};
    if (g_user) run.allowedRemotes = {QString::fromLatin1(kChecked)};
    GPtr<FlatpakTransaction> t(newTransaction(inst, run, &err));
    if (!t) return fail(errText(err));
    int added = 0;
    for (guint i = 0; i < refs->len; ++i) {
        auto *r = FLATPAK_INSTALLED_REF(g_ptr_array_index(refs, i));
        const QString name = QString::fromUtf8(flatpak_ref_get_name(FLATPAK_REF(r)));
        const bool app = flatpak_ref_get_kind(FLATPAK_REF(r)) == FLATPAK_REF_KIND_APP;
        if (app && !named.isEmpty() && !named.contains(name)) continue;
        if (!app && !named.isEmpty()) continue;            // runtimes come along as the apps need them
        if (app && named.isEmpty() && keep.contains(name)) {   // kept at a version, or only until there's a newer one than it skips
            const QJsonObject k = keep.value(name).toObject();
            const char *latest = flatpak_installed_ref_get_latest_commit(r);
            if (k.value(QStringLiteral("until")).toString() != QLatin1String("newer") || !latest || k.value(QStringLiteral("skippedCommit")).toString() == QLatin1String(latest)) continue;
            QJsonObject rest = held();
            rest.remove(name);
            writeJson(QStringLiteral("held.json"), rest);
        }
        g_autofree char *full = flatpak_ref_format_ref(FLATPAK_REF(r));
        g_clear_error(&err);
        if (flatpak_transaction_add_update(t.get(), full, nullptr, nullptr, &err)) ++added;
    }
    if (added == 0) { say({{"done", true}, {"nothing", true}}); return 0; }
    const int rc = runTransaction(t.get(), run);
    recordUpdates(inst, run.updatedApps, kind);
    if (rc != 0) return rc;
    say({{"done", true}, {"updated", int(run.updatedApps.size())}});
    return 0;
}

int cmdGoBack(FlatpakInstallation *inst, const QString &id)
{
    if (!validAppId(id)) return fail(QStringLiteral("not an app: %1").arg(id), QStringLiteral("usage"), 3);
    GPtr<FlatpakInstalledRef> now(installedApp(inst, id));
    if (!now) return fail(QStringLiteral("%1 isn’t installed").arg(id));
    const QString commit = QString::fromUtf8(flatpak_ref_get_commit(FLATPAK_REF(now.get())));
    // The last update that led here
    const QJsonArray list = readJson(QStringLiteral("history.json")).value(id).toArray();
    QJsonObject last;
    for (int i = int(list.size()) - 1; i >= 0; --i) {
        const QJsonObject e = list.at(i).toObject();
        if (e.value(QStringLiteral("toCommit")).toString() == commit && !e.value(QStringLiteral("fromCommit")).toString().isEmpty()) { last = e; break; }
    }
    if (last.isEmpty()) return fail(QStringLiteral("Zirah has no version of %1 before this one").arg(id), QStringLiteral("nohistory"));
    Run run;
    run.allowedRemotes = {QString::fromUtf8(flatpak_installed_ref_get_origin(now.get()))};
    g_autoptr(GError) err = nullptr;
    GPtr<FlatpakTransaction> t(newTransaction(inst, run, &err));
    if (!t) return fail(errText(err));
    g_autofree char *full = flatpak_ref_format_ref(FLATPAK_REF(now.get()));
    const QByteArray to = last.value(QStringLiteral("fromCommit")).toString().toUtf8();
    if (!flatpak_transaction_add_update(t.get(), full, nullptr, to.constData(), &err)) return fail(errText(err));
    const int rc = runTransaction(t.get(), run);
    if (rc != 0) return rc;
    recordUpdates(inst, {QJsonObject{{"app", id}, {"ref", QString::fromUtf8(full)}, {"fromCommit", commit},
                                     {"fromVersion", last.value(QStringLiteral("toVersion")).toString()}}}, QStringLiteral("back"));
    // Kept there until the person lets it update
    QJsonObject keep = held();
    keep.insert(id, QJsonObject{{"commit", last.value(QStringLiteral("fromCommit")).toString()},
                                {"version", last.value(QStringLiteral("fromVersion")).toString()},
                                {"skipped", last.value(QStringLiteral("toVersion")).toString()},
                                {"when", double(QDateTime::currentSecsSinceEpoch())}});
    writeJson(QStringLiteral("held.json"), keep);
    say({{"done", true}});
    return 0;
}

int cmdBackTo(FlatpakInstallation *inst, const QString &id, const QString &commit, bool skip)
{
    static const QRegularExpression hex(QStringLiteral("^[0-9a-f]{64}$"));
    if (!validAppId(id) || !hex.match(commit).hasMatch()) return fail(QStringLiteral("not an app's version: %1 %2").arg(id, commit), QStringLiteral("usage"), 3);
    GPtr<FlatpakInstalledRef> now(installedApp(inst, id));
    if (!now) return fail(QStringLiteral("%1 isn’t installed").arg(id));
    const QString from = QString::fromUtf8(flatpak_ref_get_commit(FLATPAK_REF(now.get())));
    // Only a version that was here: not just any old one, with holes since closed
    QString version, fromVersion;
    bool known = commit == from;
    for (const QJsonValue &v : readJson(QStringLiteral("history.json")).value(id).toArray()) {
        const QJsonObject e = v.toObject();
        for (const char *side : {"from", "to"}) {
            const QString c = e.value(QLatin1String(side) + QLatin1String("Commit")).toString(), n = e.value(QLatin1String(side) + QLatin1String("Version")).toString();
            if (c == commit) known = true, version = n;
            if (c == from) fromVersion = n;
        }
    }
    if (!known) return fail(QStringLiteral("%1 was never at that version here").arg(id), QStringLiteral("refused"), 2);
    if (commit != from) {
        Run run;
        run.allowedRemotes = {QString::fromUtf8(flatpak_installed_ref_get_origin(now.get()))};
        g_autoptr(GError) err = nullptr;
        GPtr<FlatpakTransaction> t(newTransaction(inst, run, &err));
        if (!t) return fail(errText(err));
        g_autofree char *full = flatpak_ref_format_ref(FLATPAK_REF(now.get()));
        const QByteArray to = commit.toUtf8();
        if (!flatpak_transaction_add_update(t.get(), full, nullptr, to.constData(), &err)) return fail(errText(err));
        const int rc = runTransaction(t.get(), run);
        if (rc != 0) return rc;
        recordUpdates(inst, {QJsonObject{{"app", id}, {"ref", QString::fromUtf8(full)}, {"fromCommit", from}, {"fromVersion", fromVersion}}}, QStringLiteral("back"));
    }
    QJsonObject keep = held();
    QString left = from;
    if (skip && commit == from)   // asked afterwards: the version it left last
        for (const QJsonValue &v : readJson(QStringLiteral("history.json")).value(id).toArray())
            if (const QJsonObject e = v.toObject(); e.value(QStringLiteral("toCommit")).toString() == commit && e.value(QStringLiteral("fromCommit")).toString().size() == 64) {
                left = e.value(QStringLiteral("fromCommit")).toString();
                fromVersion = e.value(QStringLiteral("fromVersion")).toString();
            }
    if (skip && commit != left)
        keep.insert(id, QJsonObject{{"commit", commit}, {"version", version}, {"skipped", fromVersion}, {"skippedCommit", left}, {"until", QStringLiteral("newer")},
                                    {"when", double(QDateTime::currentSecsSinceEpoch())}});
    else keep.remove(id);
    writeJson(QStringLiteral("held.json"), keep);
    say({{"done", true}});
    return 0;
}

int cmdRelease(FlatpakInstallation *inst, const QString &id)
{
    if (!validAppId(id)) return fail(QStringLiteral("not an app: %1").arg(id), QStringLiteral("usage"), 3);
    QJsonObject keep = held();
    keep.remove(id);
    writeJson(QStringLiteral("held.json"), keep);
    return cmdUpdate(inst, {id});
}

int cmdRemove(FlatpakInstallation *inst, const QString &id)
{
    // (one of the person's own apps needs nobody)
    if (!kAdmin && !g_user) return fail(QStringLiteral("Removing an app needs the administrator"), QStringLiteral("refused"), 2);
    if (!validAppId(id)) return fail(QStringLiteral("not an app: %1").arg(id), QStringLiteral("usage"), 3);
    g_autoptr(GError) err = nullptr;
    g_autoptr(GPtrArray) apps = flatpak_installation_list_installed_refs_by_kind(inst, FLATPAK_REF_KIND_APP, nullptr, &err);
    if (!apps) return fail(errText(err));
    Run run;
    GPtr<FlatpakTransaction> t(newTransaction(inst, run, &err));
    if (!t) return fail(errText(err));
    flatpak_transaction_set_include_unused_uninstall_ops(t.get(), TRUE);
    flatpak_transaction_set_disable_related(t.get(), FALSE);
    int found = 0;
    for (guint i = 0; i < apps->len; ++i) {
        auto *r = FLATPAK_INSTALLED_REF(g_ptr_array_index(apps, i));
        if (QString::fromUtf8(flatpak_ref_get_name(FLATPAK_REF(r))) != id) continue;
        g_autofree char *full = flatpak_ref_format_ref(FLATPAK_REF(r));
        g_clear_error(&err);
        if (flatpak_transaction_add_uninstall(t.get(), full, &err)) ++found;
    }
    if (found == 0) return fail(QStringLiteral("%1 isn’t installed").arg(id), QStringLiteral("notinstalled"));
    const int rc = runTransaction(t.get(), run);
    if (rc != 0) return rc;
    QJsonObject keep = held();
    keep.remove(id);
    writeJson(QStringLiteral("held.json"), keep);
    say({{"done", true}});
    return 0;
}

int cmdCommunity(FlatpakInstallation *inst, bool on)
{
    if (!kAdmin) return fail(QStringLiteral("Community apps need the administrator"), QStringLiteral("refused"), 2);
    auto flatpak = [](const QStringList &args) {
        QProcess p;
        p.setProcessChannelMode(QProcess::MergedChannels);
        p.start(QStringLiteral("/usr/bin/flatpak"), args);
        p.waitForFinished(120000);
        return p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0 ? QString() : QString::fromUtf8(p.readAll()).trimmed();
    };
    GPtr<FlatpakRemote> remote(flatpak_installation_get_remote_by_name(inst, kCommunity, nullptr, nullptr));
    if (on) {
        if (!remote) {
            const QString e = flatpak([&] {
                return QStringList{QStringLiteral("remote-add"), QStringLiteral("--system"), QStringLiteral("--if-not-exists"),
                                   QStringLiteral("--prio=0"), QStringLiteral("--title=Flathub community apps"),
                                   QString::fromLatin1(kCommunity), QString::fromLatin1(kRepoFile)};
            }());
            if (!e.isEmpty()) return fail(e);
        }
        const QString e = flatpak({QStringLiteral("remote-modify"), QStringLiteral("--system"), QStringLiteral("--enable"),
                                   QStringLiteral("--enumerate"), QString::fromLatin1(kCommunity)});
        if (!e.isEmpty()) return fail(e);
        flatpak_installation_drop_caches(inst, nullptr, nullptr);
        g_autoptr(GError) err = nullptr;
        say({{"progress", 50}, {"status", QStringLiteral("refreshing %1").arg(QLatin1String(kCommunity))}});
        if (!flatpak_installation_update_appstream_full_sync(inst, kCommunity, nullptr, nullptr, nullptr, nullptr, g_stop, &err))
            say({{"warning", errText(err)}});
    } else if (remote) {
        // Community apps already here keep their updates; nothing new is listed
        bool inUse = false;
        g_autoptr(GPtrArray) apps = flatpak_installation_list_installed_refs(inst, nullptr, nullptr);
        for (guint i = 0; apps && i < apps->len; ++i)
            if (qstrcmp(flatpak_installed_ref_get_origin(FLATPAK_INSTALLED_REF(g_ptr_array_index(apps, i))), kCommunity) == 0) inUse = true;
        const QString e = inUse ? flatpak({QStringLiteral("remote-modify"), QStringLiteral("--system"), QStringLiteral("--no-enumerate"), QString::fromLatin1(kCommunity)})
                                : flatpak({QStringLiteral("remote-delete"), QStringLiteral("--system"), QStringLiteral("--force"), QString::fromLatin1(kCommunity)});
        if (!e.isEmpty()) return fail(e);
    }
    say({{"done", true}});
    return 0;
}

int cmdAutoUpdate(bool on)
{
    QJsonObject s = readJson(QStringLiteral("settings.json"));
    s.insert(QStringLiteral("autoUpdate"), on);
    writeJson(QStringLiteral("settings.json"), s);
    say({{"done", true}});
    return 0;
}

// The timer's run: refresh, then update unless switched off or on a metered network
int cmdAuto(FlatpakInstallation *inst)
{
    QJsonObject status = readJson(QStringLiteral("status.json"));
    // On battery it waits for the charger (Control Panel › Power & Battery):
    // zirah-power-helper starts it then, by the note left in /run/zirah.
    // Not for ever, since updates also mend security holes: after a day with
    // half a battery or more, after three days with a quarter
    // A game plays: after it (zirah-power-helper game off starts it again by the same note)
    if (zirah::power::gameWaits()) {
        QDir().mkpath(QStringLiteral("/run/zirah"));
        QFile note(QStringLiteral("/run/zirah/store-waits-for-power"));
        if (note.open(QIODevice::WriteOnly)) note.close();
        say({{"done", true}, {"waiting", 0}});
        return 0;
    }
    if (const zirah::power::Now power = zirah::power::read(); power.onBattery && zirah::power::backgroundWaits()) {
        const double days = (double(QDateTime::currentSecsSinceEpoch()) - status.value(QStringLiteral("lastCheck")).toDouble()) / 86400;
        if (!(days >= 1 && power.percent >= 50) && !(days >= 3 && power.percent >= 25)) {
            QJsonObject waiting = status.value(QStringLiteral("waiting")).toObject();
            waiting.insert(QStringLiteral("why"), QStringLiteral("battery"));
            waiting.insert(QStringLiteral("since"), double(QDateTime::currentSecsSinceEpoch()));
            status.insert(QStringLiteral("waiting"), waiting);
            writeJson(QStringLiteral("status.json"), status);
            QDir().mkpath(QStringLiteral("/run/zirah"));
            QFile note(QStringLiteral("/run/zirah/store-waits-for-power"));
            if (note.open(QIODevice::WriteOnly)) note.close();
            say({{"done", true}, {"waiting", waiting.value(QStringLiteral("count")).toInt()}});
            return 0;
        }
    }
    status.insert(QStringLiteral("lastCheck"), double(QDateTime::currentSecsSinceEpoch()));
    writeJson(QStringLiteral("status.json"), status);
    if (cmdRefresh(inst) == 4) return 4;
    const bool autoUpdate = readJson(QStringLiteral("settings.json")).value(QStringLiteral("autoUpdate")).toBool(true);
    QString network;
    const bool metered = meteredNow(&network);
    if (!autoUpdate || metered) {
        // Count what waits (the list is small; nothing is downloaded)
        g_autoptr(GPtrArray) refs = flatpak_installation_list_installed_refs_for_update(inst, g_stop, nullptr);
        if (stopped()) return failStopped();
        const QJsonObject keep = held();
        int count = 0;
        double bytes = 0;
        for (guint i = 0; refs && i < refs->len; ++i) {
            auto *r = FLATPAK_INSTALLED_REF(g_ptr_array_index(refs, i));
            if (flatpak_ref_get_kind(FLATPAK_REF(r)) == FLATPAK_REF_KIND_APP && keep.contains(QString::fromUtf8(flatpak_ref_get_name(FLATPAK_REF(r))))) continue;
            ++count;
            guint64 dl = 0;
            g_autofree char *full = flatpak_ref_format_ref(FLATPAK_REF(r));
            GPtr<FlatpakRemoteRef> rr(flatpak_installation_fetch_remote_ref_sync_full(inst, flatpak_installed_ref_get_origin(r), flatpak_ref_get_kind(FLATPAK_REF(r)),
                                                                                       flatpak_ref_get_name(FLATPAK_REF(r)), flatpak_ref_get_arch(FLATPAK_REF(r)),
                                                                                       flatpak_ref_get_branch(FLATPAK_REF(r)), FLATPAK_QUERY_FLAGS_ONLY_CACHED, g_stop, nullptr));
            if (rr) dl = flatpak_remote_ref_get_download_size(rr.get());
            bytes += double(dl);
        }
        status = readJson(QStringLiteral("status.json"));
        status.insert(QStringLiteral("waiting"), QJsonObject{{"count", count}, {"bytes", bytes}, {"why", metered ? QStringLiteral("metered") : QStringLiteral("off")},
                                                             {"network", network}, {"since", double(QDateTime::currentSecsSinceEpoch())}});
        writeJson(QStringLiteral("status.json"), status);
        say({{"done", true}, {"waiting", count}});
        return 0;
    }
    const int rc = cmdUpdate(inst, {});
    if (rc == 4) return rc;   // stopped: what waits is counted next time
    status = readJson(QStringLiteral("status.json"));
    status.remove(QStringLiteral("waiting"));
    writeJson(QStringLiteral("status.json"), status);
    // Runtimes no app needs any more go too
    g_autoptr(GPtrArray) unused = flatpak_installation_list_unused_refs(inst, nullptr, nullptr, nullptr);
    if (unused && unused->len > 0) {
        Run run;
        GPtr<FlatpakTransaction> t(newTransaction(inst, run, nullptr));
        for (guint i = 0; t && i < unused->len; ++i) {
            g_autofree char *full = flatpak_ref_format_ref(FLATPAK_REF(g_ptr_array_index(unused, i)));
            flatpak_transaction_add_uninstall(t.get(), full, nullptr);
        }
        if (t) runTransaction(t.get(), run);
    }
    return rc;
}

// --user: the person's own "flathub", Flathub's verified subset as the system's
// is (zirah-flathub.service); added the first time, set back if it was changed
int userFlathub()
{
    auto flatpak = [](const QStringList &args, QString *out = nullptr) {
        QProcess p;
        p.setProcessChannelMode(QProcess::MergedChannels);
        p.start(QStringLiteral("/usr/bin/flatpak"), args);
        if (!p.waitForFinished(120000)) { p.kill(); p.waitForFinished(); return false; }
        if (out) *out = QString::fromUtf8(p.readAll());
        return p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
    };
    QString list;
    flatpak({QStringLiteral("remotes"), QStringLiteral("--user"), QStringLiteral("--show-disabled"), QStringLiteral("--columns=name,subset,options")}, &list);
    bool there = false, verified = false, disabled = false;
    for (const QString &line : list.split(QLatin1Char('\n'))) {
        const QStringList f = line.split(QRegularExpression(QStringLiteral("[\\s,]+")), Qt::SkipEmptyParts);
        if (f.value(0) != QLatin1String(kChecked)) continue;
        there = true;
        verified = f.contains(QStringLiteral("verified"));
        disabled = f.contains(QStringLiteral("disabled"));
    }
    if (!there) {
        say({{"progress", 0}, {"status", QStringLiteral("refreshing flathub")}});
        if (!flatpak({QStringLiteral("remote-add"), QStringLiteral("--user"), QStringLiteral("--if-not-exists"), QStringLiteral("--subset=verified"),
                      QStringLiteral("--title=Flathub"), QString::fromLatin1(kChecked), QString::fromLatin1(kRepoFile)}))
            return fail(QStringLiteral("Flathub couldn’t be set up for this account"), QStringLiteral("noremote"));
        return 0;
    }
    if (!verified || disabled) {
        if (!flatpak({QStringLiteral("remote-modify"), QStringLiteral("--user"), QStringLiteral("--subset=verified"), QStringLiteral("--enable"), QString::fromLatin1(kChecked)}))
            return fail(QStringLiteral("This account’s Flathub couldn’t be set to checked apps only"), QStringLiteral("noremote"));
    }
    return 0;
}

}   // namespace

int main(int argc, char *argv[])
{
    g_stop = g_cancellable_new();
    QCoreApplication app(argc, argv);
    QStringList args = app.arguments().mid(1);
    bool watchStdin = false;
    while (!args.isEmpty() && args.first().startsWith(QLatin1String("--"))) {
        const QString option = args.takeFirst();
        if (option == QLatin1String("--watch-stdin")) {
            watchStdin = true;
        } else if (option == QLatin1String("--user")) {
            // The person's own installation: as themselves, never as root
            if (kAdmin) return fail(QStringLiteral("--user is zirah-store-helper’s"), QStringLiteral("usage"), 3);
            if (geteuid() == 0 || qEnvironmentVariableIsSet("PKEXEC_UID")) return fail(QStringLiteral("--user is for the person’s own apps, not root"), QStringLiteral("usage"), 3);
            g_user = true;
        } else {
            return fail(QStringLiteral("unknown option: %1").arg(option), QStringLiteral("usage"), 3);
        }
    }
    if (!g_user && geteuid() != 0) return fail(QStringLiteral("run through pkexec"), QStringLiteral("usage"), 3);
    const bool viaPkexec = qEnvironmentVariableIsSet("PKEXEC_UID");
    if (args.isEmpty()) return fail(QStringLiteral("no command"), QStringLiteral("usage"), 3);
    const QString cmd = args.first();
    if (cmd == QLatin1String("auto") && viaPkexec) return fail(QStringLiteral("auto is the timer's"), QStringLiteral("usage"), 3);

    // Told to stop (see the top). zirah-browser's Stop closes a pipe on standard input.
    if (cmd == QLatin1String("refresh")) g_grace = std::chrono::milliseconds(1000);
    struct stat in{};
    if (cmd == QLatin1String("browser") && ::fstat(0, &in) == 0 && S_ISFIFO(in.st_mode)) watchStdin = true;
    watchForStop(watchStdin);
    // The caller's death, from the kernel (pkexec's exec cleared any such
    // wish; the timer's caller is PID 1, which doesn't go away)
    if (viaPkexec || g_user) {
        const pid_t parent = ::getppid();
        ::prctl(PR_SET_PDEATHSIG, SIGTERM);
        if (::getppid() != parent || parent == 1) stopNow();   // gone already
    }

    // Flatpak's own child processes (bwrap for triggers, ldconfig) get a plain environment
    ::umask(022);
    qputenv("PATH", "/usr/sbin:/usr/bin:/sbin:/bin");
    qunsetenv("FLATPAK_SYSTEM_DIR");
    qunsetenv("FLATPAK_CONFIG_DIR");
    qunsetenv("FLATPAK_USER_DIR");
    qunsetenv("GIO_EXTRA_MODULES");
    qunsetenv("LD_PRELOAD");

    if (g_user) {
        const bool known = (cmd == QLatin1String("install") && args.size() == 2) || cmd == QLatin1String("update") || (cmd == QLatin1String("remove") && args.size() == 2);
        if (!known) return fail(QStringLiteral("--user: install REF, update [APPID…] or remove APPID"), QStringLiteral("usage"), 3);
    }

    // One at a time: the timer and a person can't change the apps together
    // (the person's own: one of their changes at a time)
    const QByteArray lockPath = g_user ? QFile::encodeName(qEnvironmentVariable("XDG_RUNTIME_DIR", QDir::tempPath()) + QStringLiteral("/zirah-store-user.lock"))
                                       : QByteArray("/run/zirah-store.lock");
    const int lock = ::open(lockPath.constData(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (lock >= 0 && ::flock(lock, LOCK_EX | LOCK_NB) != 0) {
        say({{"status", QStringLiteral("waiting")}, {"progress", 0}});
        // (and stops while it waits, too)
        while (::flock(lock, LOCK_EX | LOCK_NB) != 0 && (errno == EWOULDBLOCK || errno == EINTR)) {
            if (stopped()) return failStopped();
            ::usleep(200 * 1000);
        }
    }
    if (stopped()) return failStopped();

    g_autoptr(GError) err = nullptr;
    if (g_user && cmd == QLatin1String("install")) {
        if (const int rc = userFlathub()) return rc;
    }
    GPtr<FlatpakInstallation> inst(g_user ? flatpak_installation_new_user(nullptr, &err) : flatpak_installation_new_system(nullptr, &err));
    if (!inst) return fail(errText(err));
    flatpak_installation_set_no_interaction(inst.get(), TRUE);

    const QString a1 = args.value(1), a2 = args.value(2);
    if (cmd == QLatin1String("install") && args.size() >= 2) return cmdInstall(inst.get(), a1, kAdmin ? a2 : QString());
    if (cmd == QLatin1String("browser") && args.size() == 2) return cmdBrowser(inst.get(), a1);
    if (cmd == QLatin1String("game") && args.size() == 2) return cmdGame(inst.get(), a1);
    if (cmd == QLatin1String("update")) return cmdUpdate(inst.get(), args.mid(1));
    if (cmd == QLatin1String("goback") && args.size() == 2) return cmdGoBack(inst.get(), a1);
    if (cmd == QLatin1String("release") && args.size() == 2) return cmdRelease(inst.get(), a1);
    if (cmd == QLatin1String("backto") && (args.size() == 3 || (args.size() == 4 && args.at(3) == QLatin1String("--skip")))) return cmdBackTo(inst.get(), a1, a2, args.size() == 4);
    if (cmd == QLatin1String("refresh")) return cmdRefresh(inst.get());
    if (cmd == QLatin1String("autoupdate") && (a1 == QLatin1String("on") || a1 == QLatin1String("off"))) return cmdAutoUpdate(a1 == QLatin1String("on"));
    if (cmd == QLatin1String("auto")) return cmdAuto(inst.get());
    if (cmd == QLatin1String("remove") && args.size() == 2) return cmdRemove(inst.get(), a1);
    if (cmd == QLatin1String("community") && (a1 == QLatin1String("on") || a1 == QLatin1String("off"))) return cmdCommunity(inst.get(), a1 == QLatin1String("on"));
    return fail(QStringLiteral("unknown command: %1").arg(args.join(QLatin1Char(' '))), QStringLiteral("usage"), 3);
}
