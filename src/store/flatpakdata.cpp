#include "flatpakdata.h"

// GLib names a struct field "signals", which Qt defines as a keyword
#pragma push_macro("signals")
#undef signals
#include <flatpak.h>
#pragma pop_macro("signals")

#include <algorithm>
#include <memory>

namespace store
{
namespace
{
template <typename T> struct GFree
{
    void operator()(T *p) const { if (p) g_object_unref(p); }
};
template <typename T> using GPtr = std::unique_ptr<T, GFree<T>>;

QByteArray bytes(GBytes *b)
{
    if (!b) return {};
    gsize n = 0;
    const auto *d = static_cast<const char *>(g_bytes_get_data(b, &n));
    return QByteArray(d, qsizetype(n));
}

QString str(const char *s) { return s ? QString::fromUtf8(s) : QString(); }

QString runtimeOf(const QByteArray &metadata)
{
    for (const QByteArray &line : metadata.split('\n'))
        if (line.startsWith("runtime=")) return QString::fromUtf8(line.mid(8)).trimmed();
    return {};
}
}   // namespace

Snapshot readFlatpak(bool withUpdates, bool alsoUser)
{
    Snapshot s;
    s.arch = str(flatpak_get_default_arch());
    g_autoptr(GError) err = nullptr;
    GPtr<FlatpakInstallation> inst(flatpak_installation_new_system(nullptr, &err));
    if (!inst) { s.error = str(err ? err->message : nullptr); return s; }
    flatpak_installation_set_no_interaction(inst.get(), TRUE);

    // Remotes: flathub (checked) and flathub-community
    QStringList listed;
    g_autoptr(GPtrArray) remotes = flatpak_installation_list_remotes(inst.get(), nullptr, nullptr);
    for (guint i = 0; remotes && i < remotes->len; ++i) {
        auto *r = FLATPAK_REMOTE(g_ptr_array_index(remotes, i));
        const QString name = str(flatpak_remote_get_name(r));
        if (flatpak_remote_get_disabled(r)) continue;
        if (name == QLatin1String("flathub")) { s.flathub = true; listed.prepend(name); }
        if (name == QLatin1String("flathub-community")) {
            s.communityPresent = true;
            if (!flatpak_remote_get_noenumerate(r)) { s.communityOn = true; listed << name; }
        }
    }
    // What each remote offers, from the list Flatpak keeps (the helper's
    // refresh fetches it); without one, ask the remote
    for (const QString &name : listed) {
        g_clear_error(&err);
        g_autoptr(GPtrArray) refs = flatpak_installation_list_remote_refs_sync_full(inst.get(), name.toUtf8().constData(),
                                                                                     FLATPAK_QUERY_FLAGS_ONLY_CACHED, nullptr, &err);
        if (!refs) {
            g_clear_error(&err);
            refs = flatpak_installation_list_remote_refs_sync_full(inst.get(), name.toUtf8().constData(), FLATPAK_QUERY_FLAGS_NONE, nullptr, &err);
        }
        if (!refs) { if (s.error.isEmpty()) s.error = str(err ? err->message : nullptr); continue; }
        for (guint i = 0; i < refs->len; ++i) {
            auto *r = FLATPAK_REMOTE_REF(g_ptr_array_index(refs, i));
            if (flatpak_ref_get_kind(FLATPAK_REF(r)) == FLATPAK_REF_KIND_RUNTIME) {
                g_autofree char *full = flatpak_ref_format_ref(FLATPAK_REF(r));
                const QString key = str(full);
                if (!s.runtimesOffered.contains(key)) {
                    RemoteInfo rt;
                    rt.ref = key;
                    rt.remote = name;
                    rt.download = qint64(flatpak_remote_ref_get_download_size(r));
                    rt.installed = qint64(flatpak_remote_ref_get_installed_size(r));
                    s.runtimesOffered.insert(key, rt);
                }
                continue;
            }
            if (flatpak_ref_get_kind(FLATPAK_REF(r)) != FLATPAK_REF_KIND_APP) continue;
            if (str(flatpak_ref_get_arch(FLATPAK_REF(r))) != s.arch) continue;
            const QString id = str(flatpak_ref_get_name(FLATPAK_REF(r)));
            if (name == QLatin1String("flathub")) s.checked.insert(id);
            if (s.remote.contains(id)) continue;        // flathub first
            g_autofree char *full = flatpak_ref_format_ref(FLATPAK_REF(r));
            RemoteInfo info;
            info.ref = str(full);
            info.remote = name;
            info.download = qint64(flatpak_remote_ref_get_download_size(r));
            info.installed = qint64(flatpak_remote_ref_get_installed_size(r));
            info.metadata = bytes(flatpak_remote_ref_get_metadata(r));
            s.remote.insert(id, info);
        }
    }

    // Installed apps and runtimes
    g_clear_error(&err);
    g_autoptr(GPtrArray) installed = flatpak_installation_list_installed_refs(inst.get(), nullptr, &err);
    QHash<QString, int> runtimeUsers;
    for (guint i = 0; installed && i < installed->len; ++i) {
        auto *r = FLATPAK_INSTALLED_REF(g_ptr_array_index(installed, i));
        g_autofree char *full = flatpak_ref_format_ref(FLATPAK_REF(r));
        if (flatpak_ref_get_kind(FLATPAK_REF(r)) == FLATPAK_REF_KIND_APP) {
            InstalledInfo a;
            a.id = str(flatpak_ref_get_name(FLATPAK_REF(r)));
            a.ref = str(full);
            a.origin = str(flatpak_installed_ref_get_origin(r));
            a.name = str(flatpak_installed_ref_get_appdata_name(r));
            a.summary = str(flatpak_installed_ref_get_appdata_summary(r));
            a.version = str(flatpak_installed_ref_get_appdata_version(r));
            a.license = str(flatpak_installed_ref_get_appdata_license(r));
            a.commit = str(flatpak_ref_get_commit(FLATPAK_REF(r)));
            a.size = qint64(flatpak_installed_ref_get_installed_size(r));
            g_autoptr(GBytes) md = flatpak_installed_ref_load_metadata(r, nullptr, nullptr);
            a.metadata = bytes(md);
            a.runtime = runtimeOf(a.metadata);
            if (!a.runtime.isEmpty()) runtimeUsers[QStringLiteral("runtime/") + a.runtime] += 1;
            s.apps << a;
        } else {
            RuntimeInfo rt;
            rt.ref = str(full);
            rt.id = str(flatpak_ref_get_name(FLATPAK_REF(r)));
            rt.branch = str(flatpak_ref_get_branch(FLATPAK_REF(r)));
            rt.size = qint64(flatpak_installed_ref_get_installed_size(r));
            s.runtimes << rt;
        }
    }
    // A borrower's own apps (the store's helper --user installs them there)
    GPtr<FlatpakInstallation> mine;
    if (alsoUser) {
        g_clear_error(&err);
        mine.reset(flatpak_installation_new_user(nullptr, &err));
        g_autoptr(GPtrArray) own = mine ? flatpak_installation_list_installed_refs(mine.get(), nullptr, nullptr) : nullptr;
        for (guint i = 0; own && i < own->len; ++i) {
            auto *r = FLATPAK_INSTALLED_REF(g_ptr_array_index(own, i));
            g_autofree char *full = flatpak_ref_format_ref(FLATPAK_REF(r));
            if (flatpak_ref_get_kind(FLATPAK_REF(r)) == FLATPAK_REF_KIND_APP) {
                InstalledInfo a;
                a.id = str(flatpak_ref_get_name(FLATPAK_REF(r)));
                a.ref = str(full);
                a.origin = str(flatpak_installed_ref_get_origin(r));
                a.name = str(flatpak_installed_ref_get_appdata_name(r));
                a.summary = str(flatpak_installed_ref_get_appdata_summary(r));
                a.version = str(flatpak_installed_ref_get_appdata_version(r));
                a.license = str(flatpak_installed_ref_get_appdata_license(r));
                a.commit = str(flatpak_ref_get_commit(FLATPAK_REF(r)));
                a.size = qint64(flatpak_installed_ref_get_installed_size(r));
                g_autoptr(GBytes) md = flatpak_installed_ref_load_metadata(r, nullptr, nullptr);
                a.metadata = bytes(md);
                a.runtime = runtimeOf(a.metadata);
                a.user = true;
                if (!a.runtime.isEmpty()) runtimeUsers[QStringLiteral("runtime/") + a.runtime] += 1;
                // (Flatpak runs the person's own copy first)
                s.apps.erase(std::remove_if(s.apps.begin(), s.apps.end(), [&](const InstalledInfo &x) { return x.id == a.id; }), s.apps.end());
                s.apps << a;
            } else {
                RuntimeInfo rt;
                rt.ref = str(full);
                rt.id = str(flatpak_ref_get_name(FLATPAK_REF(r)));
                rt.branch = str(flatpak_ref_get_branch(FLATPAK_REF(r)));
                rt.size = qint64(flatpak_installed_ref_get_installed_size(r));
                s.runtimes << rt;
            }
        }
    }
    for (RuntimeInfo &rt : s.runtimes) rt.users = runtimeUsers.value(rt.ref);

    // The borrower's updates are their own apps' only
    if (withUpdates && alsoUser) {
        g_autoptr(GPtrArray) ups = mine ? flatpak_installation_list_installed_refs_for_update(mine.get(), nullptr, nullptr) : nullptr;
        s.updatesKnown = mine != nullptr;
        for (guint i = 0; ups && i < ups->len; ++i) {
            auto *r = FLATPAK_INSTALLED_REF(g_ptr_array_index(ups, i));
            g_autofree char *full = flatpak_ref_format_ref(FLATPAK_REF(r));
            UpdateInfo u;
            u.id = str(flatpak_ref_get_name(FLATPAK_REF(r)));
            u.ref = str(full);
            u.origin = str(flatpak_installed_ref_get_origin(r));
            u.app = flatpak_ref_get_kind(FLATPAK_REF(r)) == FLATPAK_REF_KIND_APP;
            u.user = true;
            GPtr<FlatpakRemoteRef> rr(flatpak_installation_fetch_remote_ref_sync_full(
                mine.get(), flatpak_installed_ref_get_origin(r), flatpak_ref_get_kind(FLATPAK_REF(r)), flatpak_ref_get_name(FLATPAK_REF(r)),
                flatpak_ref_get_arch(FLATPAK_REF(r)), flatpak_ref_get_branch(FLATPAK_REF(r)), FLATPAK_QUERY_FLAGS_ONLY_CACHED, nullptr, nullptr));
            if (rr) u.download = qint64(flatpak_remote_ref_get_download_size(rr.get()));
            s.updates << u;
        }
        return s;
    }

    if (withUpdates) {
        g_clear_error(&err);
        g_autoptr(GPtrArray) ups = flatpak_installation_list_installed_refs_for_update(inst.get(), nullptr, &err);
        if (ups) {
            s.updatesKnown = true;
            for (guint i = 0; i < ups->len; ++i) {
                auto *r = FLATPAK_INSTALLED_REF(g_ptr_array_index(ups, i));
                g_autofree char *full = flatpak_ref_format_ref(FLATPAK_REF(r));
                UpdateInfo u;
                u.id = str(flatpak_ref_get_name(FLATPAK_REF(r)));
                u.ref = str(full);
                u.origin = str(flatpak_installed_ref_get_origin(r));
                u.app = flatpak_ref_get_kind(FLATPAK_REF(r)) == FLATPAK_REF_KIND_APP;
                GPtr<FlatpakRemoteRef> rr(flatpak_installation_fetch_remote_ref_sync_full(
                    inst.get(), flatpak_installed_ref_get_origin(r), flatpak_ref_get_kind(FLATPAK_REF(r)), flatpak_ref_get_name(FLATPAK_REF(r)),
                    flatpak_ref_get_arch(FLATPAK_REF(r)), flatpak_ref_get_branch(FLATPAK_REF(r)), FLATPAK_QUERY_FLAGS_ONLY_CACHED, nullptr, nullptr));
                if (rr) u.download = qint64(flatpak_remote_ref_get_download_size(rr.get()));
                s.updates << u;
            }
        }
    }
    return s;
}

namespace
{
// "ready-pre-auth": everything is resolved, nothing downloaded, nobody asked
gboolean onPlanReady(FlatpakTransaction *transaction, gpointer data)
{
    auto *plan = static_cast<InstallPlan *>(data);
    GList *ops = flatpak_transaction_get_operations(transaction);
    for (GList *l = ops; l; l = l->next) {
        auto *op = FLATPAK_TRANSACTION_OPERATION(l->data);
        if (flatpak_transaction_operation_get_operation_type(op) != FLATPAK_TRANSACTION_OPERATION_INSTALL
            || flatpak_transaction_operation_get_is_skipped(op))
            continue;
        PlanPart p;
        p.ref = str(flatpak_transaction_operation_get_ref(op));
        p.download = qint64(flatpak_transaction_operation_get_download_size(op));
        p.installed = qint64(flatpak_transaction_operation_get_installed_size(op));
        const char *const *subpaths = flatpak_transaction_operation_get_subpaths(op);
        p.partial = subpaths && *subpaths;
        if (!p.partial) {
            plan->download += p.download;
            plan->installed += p.installed;
        }
        plan->parts << p;
    }
    g_list_free_full(ops, g_object_unref);
    plan->ok = true;
    return FALSE;   // stop here
}
}   // namespace

InstallPlan planInstall(const QString &remote, const QString &ref)
{
    InstallPlan plan;
    g_autoptr(GError) err = nullptr;
    GPtr<FlatpakInstallation> inst(flatpak_installation_new_system(nullptr, &err));
    if (!inst) { plan.error = str(err ? err->message : nullptr); return plan; }
    flatpak_installation_set_no_interaction(inst.get(), TRUE);
    GPtr<FlatpakTransaction> t(flatpak_transaction_new_for_installation(inst.get(), nullptr, &err));
    if (!t) { plan.error = str(err ? err->message : nullptr); return plan; }
    // As the helper runs it (helper.cpp newTransaction), so the same parts come
    flatpak_transaction_set_no_interaction(t.get(), TRUE);
    flatpak_transaction_add_default_dependency_sources(t.get());
    g_signal_connect(t.get(), "ready-pre-auth", G_CALLBACK(onPlanReady), &plan);
    if (!flatpak_transaction_add_install(t.get(), remote.toUtf8().constData(), ref.toUtf8().constData(), nullptr, &err)) {
        plan.error = str(err ? err->message : nullptr);
        return plan;
    }
    g_clear_error(&err);
    flatpak_transaction_run(t.get(), nullptr, &err);   // "Aborted" by onPlanReady, as meant
    if (!plan.ok) plan.error = str(err ? err->message : nullptr);
    return plan;
}

QByteArray fetchMetadata(const QString &remote, const QString &ref)
{
    g_autoptr(GError) err = nullptr;
    GPtr<FlatpakInstallation> inst(flatpak_installation_new_system(nullptr, &err));
    if (!inst) return {};
    GPtr<FlatpakRef> parsed(flatpak_ref_parse(ref.toUtf8().constData(), nullptr));
    if (!parsed) return {};
    g_autoptr(GBytes) b = flatpak_installation_fetch_remote_metadata_sync(inst.get(), remote.toUtf8().constData(), parsed.get(), nullptr, nullptr);
    return bytes(b);
}
}
