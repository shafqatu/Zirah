#include "passwordsapp.h"

#include "opener.h"
#include "strength.h"

#include <QClipboard>
#include <QCryptographicHash>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusVariant>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLocale>
#include <QMimeData>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>

#include <memory>

using namespace zirah::keyring;

namespace
{
QVariantMap s_start;

QString settingsFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/zirah/passwords.conf";
}

const QStringList kGroups{"all", "passkeys", "codes", "notes", "wifi", "security", "deleted"};

Group groupOf(const QString &name)
{
    if (name == "codes") return Group::Codes;
    if (name == "notes") return Group::Notes;
    if (name == "security") return Group::Security;
    if (name == "deleted") return Group::Deleted;
    if (name == "passkeys") return Group::Passkeys;
    return Group::All;
}

// Site tiles: a letter on a colour picked from the name, as the design does.
// Nothing is ever fetched from the website (no favicons).
QString tileColor(const QString &name)
{
    static const char *const palette[] = {"#2563EB", "#7C3AED", "#0F766E", "#DB2777", "#B45309", "#475569", "#0891B2", "#65A30D"};
    uint h = 0;
    for (QChar ch : name) h = (h * 31 + ch.unicode()) & 0xffff;
    return QString::fromLatin1(palette[h % 8]);
}

QString letterOf(const QString &title)
{
    for (QChar c : title)
        if (c.isLetterOrNumber()) return QString(c).toUpper();
    return QStringLiteral("·");
}

QString spacedCode(const QString &code)
{
    if (code.size() < 6) return code;
    const int half = int(code.size()) / 2;
    return code.left(half) + u' ' + code.mid(half);
}

void wipe(QString &s)
{
    if (s.isEmpty()) return;
    s.fill(QChar(u'\0'));
    s.clear();
}

QString joinNames(const QStringList &names)
{
    if (names.isEmpty()) return {};
    if (names.size() == 1) return names.first();
    if (names.size() <= 3)
        return QCoreApplication::translate("Passwords", "%1 and %2").arg(names.mid(0, names.size() - 1).join(QStringLiteral(", ")), names.last());
    return QCoreApplication::translate("Passwords", "%1, %2 and %n others", nullptr, int(names.size()) - 2).arg(names.at(0), names.at(1));
}
}

PasswordsApp *PasswordsApp::instance()
{
    static PasswordsApp *app = new PasswordsApp(qApp);
    return app;
}

PasswordsApp *PasswordsApp::create(QQmlEngine *, QJSEngine *)
{
    PasswordsApp *app = instance();
    QJSEngine::setObjectOwnership(app, QJSEngine::CppOwnership);
    return app;
}

void PasswordsApp::setStart(const QVariantMap &start) { s_start = start; }
QVariantMap PasswordsApp::start() const { return s_start; }

PasswordsApp::PasswordsApp(QObject *parent) : QObject(parent), m_settings(settingsFile(), QSettings::IniFormat)
{
    const QString saved = m_settings.value("view/group").toString();
    if (kGroups.contains(saved)) m_group = saved;
    const QString view = s_start.value("view").toString();
    if (kGroups.contains(view)) m_group = view;
    m_counts = {{"all", 0}, {"passkeys", 0}, {"codes", 0}, {"notes", 0}, {"wifi", 0}, {"security", 0}, {"deleted", 0}};

    connect(&m_client, &Client::itemsChanged, this, [this] {
        if (m_unlocked) reloadList();
        reloadCounts();
    });
    connect(&m_client, &Client::stateChanged, this, [this] {
        m_client.status([this](Status s, Error e) { applyStatus(s, e); });
    });
    m_ticker.setInterval(1000);
    connect(&m_ticker, &QTimer::timeout, this, &PasswordsApp::tick);
    m_ticker.start();
    m_hideTimer.setSingleShot(true);
    m_hideTimer.setInterval(60 * 1000);
    connect(&m_hideTimer, &QTimer::timeout, this, [this] { reveal(false); });
    m_clipTimer.setSingleShot(true);
    m_clipTimer.setInterval(60 * 1000);
#ifdef ZIRAH_KEYRING_TEST_HOOKS
    // The tests' shorter wait; installed builds don't read it (see keyring/testhooks.h)
    if (qEnvironmentVariable("ZIRAH_KEYRING_TEST") == "1" && qEnvironmentVariableIntValue("ZIRAH_PASSWORDS_CLIPBOARD_MS") > 0)
        m_clipTimer.setInterval(qEnvironmentVariableIntValue("ZIRAH_PASSWORDS_CLIPBOARD_MS"));
#endif
    connect(&m_clipTimer, &QTimer::timeout, this, &PasswordsApp::clearClipboardIfOurs);
    // Quitting with a password still on the clipboard: take it off now.
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] {
        clearClipboardIfOurs();
        forgetSecrets();
    });

    m_available = m_client.isAvailable();
    // The design's Locked state: end the 5 minutes first (they're per program,
    // and an earlier start of Passwords may still have them).
    if (view == "locked") m_client.lock();
    refresh();
}

// ---- the lock ---------------------------------------------------------------------------------------------------------
void PasswordsApp::refresh()
{
    m_client.status([this](Status s, Error e) {
        const bool was = m_unlocked;
        applyStatus(s, e);   // lists again when Passwords just opened
        if (was && m_unlocked) reloadList();
    });
}

void PasswordsApp::applyStatus(const Status &s, const Error &e)
{
    const bool was = m_unlocked;
    const bool first = !m_ready;
    m_ready = true;
    if (!e.ok()) {
        m_available = m_client.isAvailable();
        m_keyringOpen = false;
        m_unlocked = false;
        m_graceSeconds = 0;
    } else {
        m_available = true;
        m_keyringOpen = s.unlocked;
        m_unlocked = s.passwordsUnlocked && s.graceSeconds > 0;
        m_graceSeconds = m_unlocked ? s.graceSeconds : 0;
    }
    emit stateChanged();
    emit graceChanged();
    if (was && !m_unlocked) setLocked();
    if (!was && m_unlocked) reloadList();
    reloadCounts();
    // Opening Passwords asks for the login password straight away, like
    // macOS Passwords does; cancelling leaves the Locked view and its Unlock…
    const QString view = s_start.value("view").toString();
    if (first && e.ok() && !m_unlocked && s.canPrompt && view != "locked" && !s_start.value("noUnlock").toBool()) unlock();
}

void PasswordsApp::setLocked()
{
    m_unlocked = false;
    m_graceSeconds = 0;
    ++m_listGeneration;
    forgetSecrets();
    m_entries.clear();
    m_all.clear();
    m_audit.clear();
    m_listed = m_listedShown = false;
    m_rows.clear();
    m_detail.clear();
    emit stateChanged();
    emit graceChanged();
    emit rowsChanged();
    emit detailChanged();
}

void PasswordsApp::setAsking(bool on)
{
    m_asking += on ? 1 : -1;
    if (m_asking < 0) m_asking = 0;
    emit askingChanged();
}

void PasswordsApp::unlock()
{
    if (m_asking) return;
    setAsking(true);
    m_client.unlock(QStringLiteral("open"), {}, [this](bool allowed, Error e) {
        setAsking(false);
        if (allowed) refresh();
        else if (!e.ok() && !e.cancelled()) emit toast(failure(e, tr("Passwords couldn’t be unlocked.")));
    });
}

void PasswordsApp::lock()
{
    m_client.lock();
    setLocked();
}

bool PasswordsApp::handleLocked(const Error &e)
{
    if (!e.locked()) return false;
    if (m_unlocked) setLocked();
    m_client.status([this](Status s, Error e2) { applyStatus(s, e2); });
    return true;
}

QString PasswordsApp::failure(const Error &e, const QString &fallback) const
{
    if (e.name == "org.freedesktop.DBus.Error.ServiceUnknown" || e.name == "org.freedesktop.DBus.Error.NoReply")
        return tr("The keyring isn’t answering. Try again in a moment.");
    if (e.name == "org.zirah.Keyring.Error.NotFound") return tr("That item isn’t there anymore.");
    return e.message.isEmpty() ? fallback : e.message;
}

void PasswordsApp::reloadCounts()
{
    m_client.counts([this](Counts c, Error e) {
        if (!e.ok()) return;
        const QVariantMap counts{{"all", c.all}, {"logins", c.logins}, {"codes", c.codes}, {"notes", c.notes},
                                 {"wifi", 0}, {"security", c.security}, {"deleted", c.deleted}, {"passkeys", c.passkeys}};
        if (counts == m_counts) return;
        m_counts = counts;
        emit countsChanged();
    });
}

void PasswordsApp::tick()
{
    if (m_unlocked) {
        m_graceSeconds = qMax(0, m_graceSeconds - 1);
        emit graceChanged();
        if (m_graceSeconds == 0) {
            // The keyring wipes the key now; ask, and show the Locked view.
            setLocked();
            m_client.status([this](Status s, Error e) { applyStatus(s, e); });
            return;
        }
    }
    if (m_codes.isEmpty()) return;
    QStringList due;
    for (auto it = m_codes.begin(); it != m_codes.end(); ++it) {
        QVariantMap c = it.value().toMap();
        const int left = c.value("secondsLeft").toInt() - 1;
        c.insert("secondsLeft", qMax(0, left));
        it.value() = c;
        if (left <= 0) due << it.key();
    }
    emit codesChanged();
    for (const QString &id : due) fetchCode(id);
}

// ---- the list ---------------------------------------------------------------------------------------------------------
void PasswordsApp::setGroup(const QString &group)
{
    if (!kGroups.contains(group) || group == m_group) return;
    m_group = group;
    m_settings.setValue("view/group", group);
    emit groupChanged();
    m_listed = false;
    m_entries.clear();
    buildRows();
    if (m_unlocked) reloadList();
}

void PasswordsApp::setSearch(const QString &search)
{
    if (search == m_search) return;
    m_search = search;
    emit searchChanged();
    if (m_unlocked) reloadList();
}

void PasswordsApp::reloadList()
{
    const int generation = ++m_listGeneration;
    if (m_group == "wifi") {
        // iwd keeps Wi-Fi passwords (root's, /var/lib/iwd) and nothing hands
        // them to the keyring: honestly empty.
        m_entries.clear();
        m_listed = true;
        buildRows();
    } else {
        m_client.list(groupOf(m_group), m_search, [this, generation](QList<Entry> list, Error e) {
            if (generation != m_listGeneration || handleLocked(e)) return;
            if (!e.ok()) {
                emit toast(failure(e, tr("The list couldn’t be read.")));
                return;
            }
            m_entries = list;
            m_listed = true;
            buildRows();
        });
    }
    // Every item's title, for "Also used for Library and Fieldnote Roastery",
    // and the on-device check (weak, reused) behind the Security group.
    m_client.list(Group::All, {}, [this, generation](QList<Entry> list, Error e) {
        if (generation != m_listGeneration || !e.ok()) return;
        m_all.clear();
        for (const Entry &x : list) m_all.insert(x.id, x);
        if (m_listed) buildRows();
    });
    m_client.audit([this, generation](QList<AuditResult> list, Error e) {
        if (generation != m_listGeneration || !e.ok()) return;
        m_audit.clear();
        for (const AuditResult &a : list) m_audit.insert(a.id, a);
        if (m_listed) buildRows();
    });
}

const Entry *PasswordsApp::entry(const QString &id) const
{
    for (const Entry &e : m_entries)
        if (e.id == id) return &e;
    return nullptr;
}

QString PasswordsApp::titleOf(const QString &id) const
{
    if (m_all.contains(id)) return m_all.value(id).title;
    if (const Entry *e = entry(id)) return e->title;
    return {};
}

QVariantMap PasswordsApp::rowOf(const Entry &e) const
{
    QString sub;
    bool warn = false;
    const AuditResult audit = m_audit.value(e.id);
    const bool reused = m_audit.contains(e.id) ? audit.reused : e.reused;
    const bool weak = m_audit.contains(e.id) ? audit.weak : e.weak;
    if (m_group == "deleted") {
        sub = tr("Deleted %1").arg(agoText(e.deleted));
    } else if (m_group == "security") {
        const int sites = int(audit.reusedWith.size()) + 1;
        if (reused && weak) sub = tr("Weak, and reused on %n websites", nullptr, sites);
        else if (reused) sub = tr("Reused on %n websites", nullptr, sites);
        else sub = tr("Weak password");
        warn = true;
    } else if (e.kind == "note") {
        sub = tr("Secure note");
    } else if (e.kind == "passkey") {
        sub = !e.username.isEmpty() ? e.username : (!e.userDisplayName.isEmpty() ? e.userDisplayName : e.rpId);
    } else {
        sub = !e.username.isEmpty() ? e.username : (!e.sites.isEmpty() ? e.sites.first() : tr("No user name"));
    }
    QVariantMap row{{"id", e.id}, {"title", e.title.isEmpty() ? tr("Untitled") : e.title}, {"sub", sub}, {"letter", letterOf(e.title)},
                    {"color", tileColor(e.title)}, {"warn", warn}, {"hasCode", e.hasCode}, {"kind", e.kind}};
    // Passkeys: when they were last used, on the right (as on the board)
    if (e.kind == "passkey" && m_group != "deleted") row.insert("when", e.lastUsed.isValid() ? usedText(e.lastUsed) : tr("Not used yet"));
    return row;
}

void PasswordsApp::buildRows()
{
    QVariantList rows;
    for (const Entry &e : m_entries) rows.append(rowOf(e));
    if (rows != m_rows || m_listed != m_listedShown) {
        m_rows = rows;
        m_listedShown = m_listed;
        emit rowsChanged();
    }
    // Keep the selection when it's still here; otherwise the first one.
    QString want = m_selectedId;
    if (!m_pendingSelect.isEmpty() && entry(m_pendingSelect)) {
        want = m_pendingSelect;
        m_pendingSelect.clear();
    }
    if (!entry(want)) want = m_entries.isEmpty() ? QString() : m_entries.first().id;
    if (want != m_selectedId) {
        select(want);
    } else {
        buildDetail();
        loadNotes();
        syncCodes();
    }
}

void PasswordsApp::select(const QString &id)
{
    if (id != m_selectedId) {
        m_selectedId = id;
        // A shown password or the notes belong to the item that was selected.
        reveal(false);
        wipe(m_notes);
        m_notesId.clear();
        m_notesLoaded = false;
        emit notesChanged();
        emit selectionChanged();
    }
    buildDetail();
    loadNotes();
    syncCodes();
}

QString PasswordsApp::whenText(const QDateTime &t) const
{
    if (!t.isValid()) return {};
    const QDate d = t.toLocalTime().date();
    const QLocale locale;
    return d.year() == QDate::currentDate().year() ? locale.toString(d, QStringLiteral("d MMMM")) : locale.toString(d, QStringLiteral("d MMMM yyyy"));
}

QString PasswordsApp::agoText(const QDateTime &t) const
{
    if (!t.isValid()) return {};
    const qint64 days = t.toLocalTime().date().daysTo(QDate::currentDate());
    if (days <= 0) return tr("today");
    if (days == 1) return tr("yesterday");
    if (days < 7) return tr("%n days ago", nullptr, int(days));
    return tr("on %1").arg(whenText(t));
}

QString PasswordsApp::usedText(const QDateTime &t) const
{
    if (!t.isValid()) return {};
    const qint64 days = t.toLocalTime().date().daysTo(QDate::currentDate());
    if (days <= 0) return tr("Used today");
    if (days == 1) return tr("Used yesterday");
    return tr("Used %1").arg(QLocale().toString(t.toLocalTime().date(), QStringLiteral("d MMM")));
}

void PasswordsApp::buildPasskeyDetail(const Entry &e)
{
    // A passkey: what it is for and where it lives. There is no secret to show:
    // the key never leaves the keyring, and the site keeps only the lock.
    const bool deleted = e.deleted.isValid();
    const QString site = !e.rpId.isEmpty() ? e.rpId : e.sites.value(0);
    const QLocale locale;
    auto day = [&](const QDateTime &t) {
        const QDate d = t.toLocalTime().date();
        const qint64 ago = d.daysTo(QDate::currentDate());
        const QString time = locale.toString(t.toLocalTime().time(), QStringLiteral("HH:mm"));
        if (ago == 0) return tr("Today, %1").arg(time);
        if (ago == 1) return tr("Yesterday, %1").arg(time);
        return locale.toString(d, QStringLiteral("d MMMM yyyy"));
    };
    QString made = locale.toString(e.created.toLocalTime().date(), QStringLiteral("d MMMM yyyy"));
    if (!e.madeIn.isEmpty()) made = tr("%1, in %2").arg(made, e.madeIn);
    QVariantList facts;
    auto fact = [&facts](const QString &label, const QString &value, const QString &sub = QString()) {
        facts << QVariantMap{{"label", label}, {"value", value}, {"sub", sub}};
    };
    fact(tr("Site"), site, tr("Signs in on its pages only, and on its own sub-sites"));
    fact(tr("User name"), !e.username.isEmpty() ? e.username : (!e.userDisplayName.isEmpty() ? e.userDisplayName : tr("None")));
    fact(tr("Made"), made);
    fact(tr("Last used"), e.lastUsed.isValid() ? day(e.lastUsed) : tr("Not yet"));
    fact(tr("Where it is"), tr("Only on this computer"), tr("It leaves only inside your locked export"));
    fact(tr("Signing in asks"), tr("Your login password, then not again for 5 minutes"));
    fact(tr("Kind"), tr("Passkey · P-256 key (ES256)"));

    QVariantMap d{{"id", e.id}, {"kind", e.kind}, {"title", e.title.isEmpty() ? site : e.title}, {"letter", letterOf(e.title)},
                  {"color", tileColor(e.title)}, {"username", e.username}, {"sites", QStringList{site}}, {"site", site},
                  {"hasPassword", false}, {"hasCode", false}, {"hasNotes", false}, {"deleted", deleted}, {"facts", facts},
                  {"chips", QStringList{tr("Only on this computer"), tr("Asks your login password")}}};
    d.insert("line", deleted ? tr("Deleted %1 · removed for good on %2").arg(whenText(e.deleted), whenText(e.purgeAt))
                             : (e.lastUsed.isValid() ? usedText(e.lastUsed) : tr("Not used yet")));
    QVariantList buttons;
    if (deleted) {
        buttons << QVariantMap{{"id", "recover"}, {"label", tr("Recover")}, {"primary", true}}
                << QVariantMap{{"id", "purge"}, {"label", tr("Delete now")}, {"primary", false}};
    }
    d.insert("buttons", buttons);
    d.insert("deleteNote", tr("Deleting it here doesn’t take it off %1’s list: remove it there too.").arg(site));
    d.insert("note", QVariantMap{{"tone", "info"},
                                 {"title", deleted ? tr("Not used to sign in anymore") : tr("The key stays here")},
                                 {"text", deleted ? tr("Recover puts it back. Delete now removes it from this computer at once; the site "
                                                       "still lists it until you remove it there.")
                                                  : tr("%1 keeps only the lock that fits it. Signing in shows Zirah’s own sheet in "
                                                       "Firefox, with your login password.").arg(site)},
                                 {"actions", QVariantList{}}});
    d.insert("foot", tr("Passkeys are made on the site, in Firefox. There’s nothing to type here."));
    if (d != m_detail) {
        m_detail = d;
        emit detailChanged();
    }
}

void PasswordsApp::buildDetail()
{
    const Entry *e = entry(m_selectedId);
    if (!e) {
        if (!m_detail.isEmpty()) {
            m_detail.clear();
            emit detailChanged();
        }
        return;
    }
    if (e->kind == "passkey") {
        buildPasskeyDetail(*e);
        return;
    }
    const bool deleted = e->deleted.isValid();
    const AuditResult audit = m_audit.value(e->id);
    const bool reused = m_audit.contains(e->id) ? audit.reused : e->reused;
    const bool weak = m_audit.contains(e->id) ? audit.weak : e->weak;
    const int strength = m_audit.contains(e->id) ? audit.strength : e->strength;
    const QDate modified = e->modified.toLocalTime().date();

    QVariantMap d{{"id", e->id}, {"kind", e->kind}, {"title", e->title.isEmpty() ? tr("Untitled") : e->title},
                  {"letter", letterOf(e->title)}, {"color", tileColor(e->title)}, {"username", e->username}, {"sites", e->sites},
                  {"hasPassword", e->hasPassword}, {"hasCode", e->hasCode}, {"hasNotes", e->hasNotes}, {"deleted", deleted},
                  {"weak", weak}, {"reused", reused}, {"strength", strength}};
    QString line;
    if (deleted) {
        line = tr("Deleted %1 · removed for good on %2").arg(whenText(e->deleted), whenText(e->purgeAt));
    } else {
        line = tr("Last changed %1").arg(QLocale().toString(modified, QStringLiteral("d MMMM yyyy")));
        if (e->lastUsed.isValid()) line += tr(" · used %1").arg(agoText(e->lastUsed));
    }
    d.insert("line", line);

    QVariantList buttons;
    if (deleted) {
        buttons << QVariantMap{{"id", "recover"}, {"label", tr("Recover")}, {"primary", true}}
                << QVariantMap{{"id", "purge"}, {"label", tr("Delete now")}, {"primary", false}};
    } else {
        buttons << QVariantMap{{"id", "edit"}, {"label", tr("Edit")}, {"primary", false}};
        if (e->kind == "login" && e->hasPassword && !e->sites.isEmpty())
            buttons << QVariantMap{{"id", "fill"}, {"label", tr("Fill in Firefox…")}, {"primary", false}};
    }
    d.insert("buttons", buttons);

    // The card under the fields: what the on-device check found.
    QString tone = "ok", noteTitle, noteText, foot;
    QVariantList actions;
    const QString keepNote = tr("Checked on this computer. Zirah never sends your passwords, or any part of them, to anyone.");
    auto fixActions = [&] {
        if (!e->sites.isEmpty()) actions << QVariantMap{{"id", "site"}, {"label", tr("Change on website…")}};
        actions << QVariantMap{{"id", "strong"}, {"label", tr("Make a strong password")}};
    };
    if (deleted) {
        tone = "info";
        noteTitle = tr("Not used to fill anymore");
        noteText = tr("Recover puts it back with everything it had. Delete now removes it from this computer at once.");
    } else if (e->kind == "note") {
        tone = "info";
        noteTitle = tr("Kept on this computer only");
        noteText = tr("Encrypted with your login password. Zirah never sends your notes anywhere.");
        foot = tr("Showing it asks for your login password, then not again for 5 minutes.");
    } else if (!e->hasPassword) {
        tone = "info";
        noteTitle = e->hasCode ? tr("Verification code only") : tr("No password saved");
        noteText = e->hasCode ? tr("Codes are made on this computer from the setup key. Nothing is sent anywhere.")
                              : tr("Edit it to add one. Passwords can make a strong one for you.");
    } else if (reused) {
        tone = "warn";
        QStringList names;
        for (const QString &other : audit.reusedWith) {
            const QString t = titleOf(other);
            if (!t.isEmpty()) names << t;
        }
        noteTitle = names.isEmpty() ? tr("Used on more than one website") : tr("Also used for %1").arg(joinNames(names));
        noteText = tr("If one of these websites loses it, the others are open too. Change it on the website, using a strong "
                      "password that Passwords makes and remembers for you.");
        fixActions();
        foot = tr("Checks run on this computer. Zirah never asks a breach service about your passwords.");
    } else if (weak) {
        tone = "warn";
        noteTitle = strength <= 1 ? tr("Easy to guess") : tr("Weak password");
        noteText = tr("It’s short or simple enough to be guessed quickly. Change it on the website, using a strong password "
                      "that Passwords makes and remembers for you.");
        fixActions();
        foot = tr("Checks run on this computer. Zirah never asks a breach service about your passwords.");
    } else {
        noteTitle = strength >= 4 ? tr("Strong, and used only here") : tr("Good, and used only here");
        noteText = keepNote;
    }
    if (foot.isEmpty() && !deleted && e->kind != "note")
        foot = tr("Showing or copying the password asks for your login password, then not again for 5 minutes. Firefox fills "
                  "it through the Zirah Passwords add-on.");
    if (m_group == "security" && !deleted)
        foot = tr("Checks run on this computer. Zirah never asks a breach service about your passwords.");
    d.insert("note", QVariantMap{{"tone", tone}, {"title", noteTitle}, {"text", noteText}, {"actions", actions}});
    d.insert("foot", foot);
    if (d != m_detail) {
        m_detail = d;
        emit detailChanged();
    }
}

// ---- secrets on screen ----------------------------------------------------------------------------------------------
void PasswordsApp::forgetSecrets()
{
    m_hideTimer.stop();
    if (!m_revealed.isEmpty() || !m_revealedId.isEmpty()) {
        wipe(m_revealed);
        m_revealedId.clear();
        emit revealedChanged();
    }
    if (!m_notes.isEmpty() || m_notesLoaded) {
        wipe(m_notes);
        m_notesId.clear();
        m_notesLoaded = false;
        emit notesChanged();
    }
    if (!m_codes.isEmpty()) {
        m_codes.clear();
        emit codesChanged();
    }
    m_codesFetching.clear();
}

void PasswordsApp::reveal(bool on)
{
    if (!on) {
        m_hideTimer.stop();
        if (m_revealed.isEmpty() && m_revealedId.isEmpty()) return;
        wipe(m_revealed);
        m_revealedId.clear();
        emit revealedChanged();
        return;
    }
    const QString id = m_selectedId;
    if (id.isEmpty()) return;
    m_client.secrets(id, QStringLiteral("show"), [this, id](Secrets s, Error e) {
        if (e.ok() && id == m_selectedId) {
            wipe(m_revealed);
            m_revealed = s.password;
            m_revealedId = id;
            m_hideTimer.start();
            emit revealedChanged();
        } else if (!e.ok() && !e.cancelled() && !handleLocked(e)) {
            emit toast(failure(e, tr("The password couldn’t be shown.")));
        }
        s.wipe();
    });
}

void PasswordsApp::loadNotes()
{
    const Entry *e = entry(m_selectedId);
    if (!e || !e->hasNotes || !m_unlocked || m_notesId == e->id) return;
    // Notes are secret too. They're shown while Passwords is open; near the
    // end of the 5 minutes, wait rather than make the keyring ask again.
    if (m_graceSeconds < 3) return;
    const QString id = e->id;
    m_notesId = id;
    m_client.secrets(id, QStringLiteral("show"), [this, id](Secrets s, Error e) {
        if (id == m_selectedId && e.ok()) {
            wipe(m_notes);
            m_notes = s.notes;
            m_notesLoaded = true;
            emit notesChanged();
        } else if (id == m_notesId) {
            m_notesId.clear();
            handleLocked(e);
        }
        s.wipe();
    });
}

void PasswordsApp::syncCodes()
{
    QSet<QString> wanted;
    if (m_unlocked) {
        if (m_group == "codes")
            for (const Entry &e : m_entries)
                if (e.hasCode) wanted.insert(e.id);
        if (const Entry *e = entry(m_selectedId); e && e->hasCode && !e->deleted.isValid()) wanted.insert(e->id);
    }
    bool changed = false;
    for (const QString &id : m_codes.keys())
        if (!wanted.contains(id)) {
            m_codes.remove(id);
            changed = true;
        }
    if (changed) emit codesChanged();
    for (const QString &id : wanted)
        if (!m_codes.contains(id)) fetchCode(id);
}

void PasswordsApp::fetchCode(const QString &id)
{
    // GetCode would show the keyring's prompt without the 5 minutes; codes
    // refresh on their own, so never let a refresh be what asks.
    if (!m_unlocked || m_graceSeconds < 3 || m_codesFetching.contains(id)) return;
    m_codesFetching.insert(id);
    m_client.code(id, [this, id](Code c, Error e) {
        m_codesFetching.remove(id);
        if (!m_unlocked) return;
        if (!e.ok()) {
            handleLocked(e);
            return;
        }
        m_codes.insert(id, QVariantMap{{"code", spacedCode(c.code)}, {"secondsLeft", c.secondsLeft}, {"period", c.period}});
        wipe(c.code);
        emit codesChanged();
    });
}

// ---- the clipboard ----------------------------------------------------------------------------------------------------
void PasswordsApp::putOnClipboard(const QString &text, bool secret)
{
    auto *mime = new QMimeData;
    mime->setText(text);
    // Clipboard managers that honour it (KDE's hint) don't keep a copy.
    if (secret) mime->setData(QStringLiteral("x-kde-passwordManagerHint"), QByteArrayLiteral("secret"));
    QGuiApplication::clipboard()->setMimeData(mime);
    if (!secret) return;
    // Remember a salted hash, not the secret, to tell whether it's still ours.
    QByteArray salt(16, '\0');
    QRandomGenerator::system()->fillRange(reinterpret_cast<quint32 *>(salt.data()), 4);
    QByteArray utf8 = text.toUtf8();
    m_clipHash = salt + QCryptographicHash::hash(salt + utf8, QCryptographicHash::Sha256);
    utf8.fill('\0');
    m_clipTimer.start();
}

void PasswordsApp::clearClipboardIfOurs()
{
    m_clipTimer.stop();
    if (m_clipHash.isEmpty()) return;
    QClipboard *clipboard = QGuiApplication::clipboard();
    QString now = clipboard->text();
    QByteArray utf8 = now.toUtf8();
    const QByteArray salt = m_clipHash.left(16);
    if (QCryptographicHash::hash(salt + utf8, QCryptographicHash::Sha256) == m_clipHash.mid(16)) clipboard->clear();
    utf8.fill('\0');
    wipe(now);
    m_clipHash.clear();
}

void PasswordsApp::copyPassword(const QString &id)
{
    m_client.secrets(id, QStringLiteral("copy"), [this](Secrets s, Error e) {
        if (e.ok() && !s.password.isEmpty()) {
            putOnClipboard(s.password, true);
            emit toast(tr("Password copied. It’s taken off the clipboard in 60 seconds."));
        } else if (e.ok()) {
            emit toast(tr("There’s no password saved here."));
        } else if (!e.cancelled() && !handleLocked(e)) {
            emit toast(failure(e, tr("The password couldn’t be copied.")));
        }
        s.wipe();
    });
}

void PasswordsApp::copyCode(const QString &id)
{
    m_client.code(id, [this](Code c, Error e) {
        if (e.ok()) {
            putOnClipboard(c.code, true);
            emit toast(tr("Code copied. It’s taken off the clipboard in 60 seconds."));
        } else if (!e.cancelled() && !handleLocked(e)) {
            emit toast(failure(e, tr("The code couldn’t be copied.")));
        }
        wipe(c.code);
    });
}

void PasswordsApp::copyText(const QString &text, const QString &what)
{
    putOnClipboard(text, false);
    if (!what.isEmpty()) emit toast(tr("%1 copied.").arg(what));
}

void PasswordsApp::openSite(const QString &host)
{
    const QString h = host.trimmed();
    if (h.isEmpty()) return;
    const QString url = QStringLiteral("https://") + h + u'/';
    if (zirah::launchApp(QStringLiteral("firefox-esr"), {url})) return;
    const QString id = zirah::defaultAppForType(QStringLiteral("x-scheme-handler/https"));
    if (id.isEmpty() || !zirah::launchApp(id, {url})) emit toast(tr("No web browser to open %1 in.").arg(h));
}

// ---- editing ----------------------------------------------------------------------------------------------------------
void PasswordsApp::loadSecrets(const QString &id)
{
    m_client.secrets(id, QStringLiteral("edit"), [this, id](Secrets s, Error e) {
        if (e.ok()) {
            emit secretsLoaded(id, {{"password", s.password}, {"notes", s.notes}, {"otpauth", s.otpauth}});
        } else {
            if (!e.cancelled() && !handleLocked(e)) emit toast(failure(e, tr("It couldn’t be opened for editing.")));
            emit secretsLoaded(id, {{"failed", true}});
        }
        s.wipe();
    });
}

void PasswordsApp::save(const QString &id, const QVariantMap &fields, const QVariantMap &secrets)
{
    SecretChanges changes;
    if (secrets.contains("password")) changes.password = secrets.value("password").toString();
    if (secrets.contains("notes")) changes.notes = secrets.value("notes").toString();
    if (secrets.contains("otpauth")) changes.otpauth = secrets.value("otpauth").toString().trimmed();
    const bool hasCode = changes.otpauth && !changes.otpauth->isEmpty();
    const QString kind = fields.value("kind").toString();
    if (id.isEmpty()) {
        m_client.create(fields, std::move(changes), [this, kind, hasCode](QString newId, Error e) {
            if (!e.ok()) {
                emit finished(QStringLiteral("save"), false, failure(e, tr("It couldn’t be saved.")), {});
                return;
            }
            // Show it where it belongs.
            const bool fits = m_group == "all" || (m_group == "notes" && kind == "note") || (m_group == "codes" && hasCode);
            m_pendingSelect = newId;
            if (!fits) setGroup(QStringLiteral("all"));
            if (!m_search.isEmpty()) setSearch({});
            emit finished(QStringLiteral("save"), true, tr("Saved on this computer."), {{"id", newId}});
        });
    } else {
        m_client.update(id, fields, std::move(changes), [this, id](Error e) {
            if (!e.ok()) {
                if (!e.cancelled()) handleLocked(e);
                emit finished(QStringLiteral("save"), false, e.cancelled() ? QString() : failure(e, tr("The changes couldn’t be saved.")), {});
                return;
            }
            // A changed password, notes or code: what's on screen is stale.
            if (id == m_revealedId) reveal(false);
            if (id == m_notesId) {
                m_notesId.clear();
                m_notesLoaded = false;
            }
            m_codes.remove(id);
            emit finished(QStringLiteral("save"), true, tr("Saved."), {{"id", id}});
        });
    }
}

void PasswordsApp::generate()
{
    m_client.generate({}, [this](QString password, Error e) {
        if (e.ok()) emit generated(password);
        else emit toast(failure(e, tr("A password couldn’t be made.")));
        wipe(password);
    });
}

QVariantMap PasswordsApp::rate(const QString &password) const
{
    const passwords::Strength s = passwords::strength(password);
    QString label;
    if (password.isEmpty()) label = QString();
    else if (s.common) label = tr("Very common");
    else if (s.weak) label = tr("Weak");
    else if (s.score >= 4) label = tr("Strong");
    else label = tr("Good");
    // A diceware word is about 12.9 bits.
    return {{"score", s.score}, {"bits", s.bits}, {"weak", s.weak}, {"common", s.common}, {"words", qMax(1, int(s.bits / 12.9 + 0.5))},
            {"label", label}, {"fraction", qBound(0.0, s.bits / 80.0, 1.0)}};
}

QVariantMap PasswordsApp::ratePassphrase(const QString &passphrase) const
{
    const passwords::Strength s = passwords::strength(passphrase);
    double bits = s.bits;
    // "correct-meadow-lantern-orbit": an attacker guesses words, not letters.
    static const QRegularExpression tokens(QStringLiteral("\\p{L}+|\\d+|[^\\p{L}\\d]+"));
    double wordBits = 0;
    int words = 0;
    for (auto it = tokens.globalMatch(passphrase); it.hasNext();) {
        const QString t = it.next().captured();
        if (t.at(0).isLetter()) {
            if (t.size() >= 3) {
                wordBits += 12.9;
                ++words;
            } else {
                wordBits += 4.7 * t.size();
            }
        } else if (t.at(0).isDigit()) {
            wordBits += 3.32 * t.size();
        } else {
            wordBits += 1;   // a separator
        }
    }
    if (words >= 2) bits = qMin(bits, wordBits);
    const bool weak = bits < 50 || s.common || passphrase.size() < 8;
    return {{"bits", bits}, {"weak", weak}, {"common", s.common}, {"words", qMax(1, int(bits / 12.9 + 0.5))},
            {"label", passphrase.isEmpty() ? QString() : (weak ? tr("Weak") : tr("Strong"))}, {"fraction", qBound(0.0, bits / 70.0, 1.0)}};
}

QString PasswordsApp::hostFrom(const QString &typed) const
{
    const QString t = typed.trimmed();
    if (t.isEmpty() || t.contains(u' ')) return {};
    QUrl url(t.contains(QStringLiteral("://")) ? t : QStringLiteral("https://") + t);
    const QString host = url.host().toLower();
    static const QRegularExpression valid(QStringLiteral("^[a-z0-9]([a-z0-9-]*[a-z0-9])?(\\.[a-z0-9]([a-z0-9-]*[a-z0-9])?)+$"));
    if (host.isEmpty() || !valid.match(host).hasMatch()) return {};
    // A name with a dot that isn't a website ("Mr. Smith") has a space; "v1.2" has no letters at the end.
    const QString last = host.section(u'.', -1);
    bool letters = false;
    for (QChar c : last) letters = letters || c.isLetter();
    const bool ipv4 = QRegularExpression(QStringLiteral("^\\d+\\.\\d+\\.\\d+\\.\\d+$")).match(host).hasMatch();
    if (!letters && !ipv4) return {};
    return host;
}

QString PasswordsApp::checkSetupKey(const QString &typed) const
{
    const QString t = typed.trimmed();
    if (t.isEmpty()) return {};
    if (t.startsWith(QStringLiteral("otpauth://"), Qt::CaseInsensitive)) {
        if (!t.startsWith(QStringLiteral("otpauth://totp/"), Qt::CaseInsensitive))
            return tr("Only time-based codes (otpauth://totp/…) are supported.");
        if (!QUrl(t).query().contains(QStringLiteral("secret="), Qt::CaseInsensitive)) return tr("The link has no setup key in it.");
        return {};
    }
    QString key = t;
    key.remove(QRegularExpression(QStringLiteral("[\\s-]")));
    key = key.toUpper();
    while (key.endsWith(u'=')) key.chop(1);
    static const QRegularExpression base32(QStringLiteral("^[A-Z2-7]+$"));
    if (!base32.match(key).hasMatch()) return tr("A setup key has only letters and the digits 2 to 7.");
    if (key.size() < 16) return tr("That setup key is too short. Copy all of it from the website.");
    return {};
}

void PasswordsApp::remove(const QString &id)
{
    const QString title = titleOf(id);
    m_client.remove(id, [this, title](Error e) {
        if (e.ok()) emit toast(tr("“%1” is in Recently deleted for 30 days.").arg(title));
        else if (!e.cancelled() && !handleLocked(e)) emit toast(failure(e, tr("It couldn’t be deleted.")));
        emit finished(QStringLiteral("delete"), e.ok(), e.message, {});
    });
}

void PasswordsApp::restore(const QString &id)
{
    const QString title = titleOf(id);
    m_client.restore(id, [this, title](Error e) {
        if (e.ok()) emit toast(tr("“%1” is back, with everything it had.").arg(title));
        else if (!e.cancelled() && !handleLocked(e)) emit toast(failure(e, tr("It couldn’t be recovered.")));
        emit finished(QStringLiteral("restore"), e.ok(), e.message, {});
    });
}

void PasswordsApp::purge(const QString &id)
{
    const QString title = titleOf(id);
    m_client.purge(id, [this, title](Error e) {
        if (e.ok()) emit toast(tr("“%1” was removed from this computer.").arg(title));
        else if (!e.cancelled() && !handleLocked(e)) emit toast(failure(e, tr("It couldn’t be deleted.")));
        emit finished(QStringLiteral("purge"), e.ok(), e.message, {});
    });
}

// ---- moving to a new install -------------------------------------------------------------------------------------------
void PasswordsApp::countAppSecrets()
{
    // What else an export carries: the passwords other programs saved (Mail's
    // accounts…), counted from the Secret Service side of the same keyring.
    // Only object paths are read, never a label or a secret.
    QDBusConnection bus = QDBusConnection::sessionBus();
    QDBusMessage m = QDBusMessage::createMethodCall("org.freedesktop.secrets", "/org/freedesktop/secrets",
                                                    "org.freedesktop.DBus.Properties", "Get");
    m.setArguments({QStringLiteral("org.freedesktop.Secret.Service"), QStringLiteral("Collections")});
    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(m, 5000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, bus] {
        watcher->deleteLater();
        const QDBusMessage r = watcher->reply();
        if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) return;
        const QDBusArgument arg = qvariant_cast<QDBusVariant>(r.arguments().first()).variant().value<QDBusArgument>();
        QList<QDBusObjectPath> paths;
        arg >> paths;
        auto total = std::make_shared<int>(0);
        auto waiting = std::make_shared<int>(0);
        for (const QDBusObjectPath &p : paths) {
            if (p.path().endsWith(QStringLiteral("/passwords"))) continue;
            ++*waiting;
            QDBusMessage get = QDBusMessage::createMethodCall("org.freedesktop.secrets", p.path(), "org.freedesktop.DBus.Properties", "Get");
            get.setArguments({QStringLiteral("org.freedesktop.Secret.Collection"), QStringLiteral("Items")});
            auto *w = new QDBusPendingCallWatcher(QDBusConnection(bus).asyncCall(get, 5000), this);
            connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, total, waiting] {
                w->deleteLater();
                const QDBusMessage ir = w->reply();
                if (ir.type() == QDBusMessage::ReplyMessage && !ir.arguments().isEmpty()) {
                    const QDBusArgument a = qvariant_cast<QDBusVariant>(ir.arguments().first()).variant().value<QDBusArgument>();
                    QList<QDBusObjectPath> items;
                    a >> items;
                    *total += int(items.size());
                }
                if (--*waiting == 0 && m_appSecrets != *total) {
                    m_appSecrets = *total;
                    emit appSecretsChanged();
                }
            });
        }
        if (*waiting == 0 && m_appSecrets != 0) {
            m_appSecrets = 0;
            emit appSecretsChanged();
        }
    });
}

QString PasswordsApp::exportFolder() const
{
    const QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return QFileInfo(docs).isDir() ? docs : QDir::homePath();
}

QString PasswordsApp::exportName() const
{
    return tr("Passwords %1").arg(QLocale().toString(QDate::currentDate(), QStringLiteral("d MMM yyyy"))) + QStringLiteral(".zirahpasswords");
}

void PasswordsApp::exportTo(const QString &path, const QString &passphrase)
{
    // Written beside the file first, so a failed export never leaves half a
    // file, nor destroys the one it was going to replace.
    const QString part = path + QStringLiteral(".part");
    m_client.exportTo(part, passphrase, [this, path, part](int items, Error e) {
        if (!e.ok()) {
            QFile::remove(part);
            if (!e.cancelled()) handleLocked(e);
            emit finished(QStringLiteral("export"), false, e.cancelled() ? QString() : failure(e, tr("The file couldn’t be written.")), {});
            return;
        }
        if (QFileInfo::exists(path)) QFile::remove(path);
        if (!QFile::rename(part, path)) {
            QFile::remove(part);
            emit finished(QStringLiteral("export"), false, tr("The file couldn’t be saved as %1.").arg(fileName(path)), {});
            return;
        }
        emit finished(QStringLiteral("export"), true,
                      (items == 1 ? tr("Exported 1 item to %2. Keep the passphrase safe, but not with the file.")
                                     : tr("Exported %1 items to %2. Keep the passphrase safe, but not with the file."))
                          .arg(items).arg(displayPath(path)),
                      {{"items", items}, {"path", path}});
    });
}

void PasswordsApp::importFrom(const QString &path, const QString &passphrase)
{
    m_client.importFrom(path, passphrase, [this](ImportResult r, Error e) {
        if (!e.ok()) {
            if (!e.cancelled()) handleLocked(e);
            emit finished(QStringLiteral("import"), false, e.cancelled() ? QString() : failure(e, tr("Nothing was imported.")), {});
            return;
        }
        QString message = r.added == 0 ? tr("Everything in that file was already here.")
                                       : (r.added == 1 ? tr("Imported 1 item.") : tr("Imported %1 items.").arg(r.added));
        if (r.added > 0 && r.skipped > 0)
            message += u' ' + (r.skipped == 1 ? tr("1 was already here.") : tr("%1 were already here.").arg(r.skipped));
        emit finished(QStringLiteral("import"), true, message, {{"added", r.added}, {"skipped", r.skipped}});
    });
}

void PasswordsApp::importCsv(const QString &path)
{
    m_client.importCsv(path, [this, path](ImportResult r, Error e) {
        if (!e.ok()) {
            if (!e.cancelled()) handleLocked(e);
            emit finished(QStringLiteral("csv"), false, e.cancelled() ? QString() : failure(e, tr("Nothing was imported.")), {});
            return;
        }
        static const QHash<QString, QString> names{{"chrome", "Chrome"}, {"firefox", "Firefox"}, {"safari", "Safari"}, {"bitwarden", "Bitwarden"}};
        const QString from = names.value(r.layout, r.layout);
        QString message = r.added == 0 ? tr("Everything in that file was already here.")
                                       : (r.added == 1 ? tr("Imported 1 password from %1.").arg(from)
                                                       : tr("Imported %1 passwords from %2.").arg(r.added).arg(from));
        if (r.added > 0 && r.skipped > 0)
            message += u' ' + (r.skipped == 1 ? tr("1 was already here.") : tr("%1 were already here.").arg(r.skipped));
        if (r.rejected > 0)
            message += u' ' + (r.rejected == 1 ? tr("1 row couldn’t be read.") : tr("%1 rows couldn’t be read.").arg(r.rejected));
        emit finished(QStringLiteral("csv"), true, message,
                      {{"added", r.added}, {"skipped", r.skipped}, {"rejected", r.rejected}, {"layout", r.layout}, {"path", path}});
    });
}

QString PasswordsApp::moveToTrash(const QString &path)
{
    if (!QFileInfo::exists(path)) return {};
    // Qt's Trash needs ~/.local/share to be there already (a new account may not have it).
    QDir().mkpath(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation));
    if (QFile::moveToTrash(path)) return {};
    return tr("“%1” couldn’t be moved to the Trash. Delete it yourself: it holds your passwords in plain text.").arg(fileName(path));
}

QString PasswordsApp::fileName(const QString &path) const { return QFileInfo(path).fileName(); }

QString PasswordsApp::displayPath(const QString &path) const
{
    const QString home = QDir::homePath();
    if (path == home) return QStringLiteral("~");
    if (path.startsWith(home + u'/')) return u'~' + path.mid(home.size());
    return path;
}

QString PasswordsApp::lastFolder() const
{
    const QString f = m_settings.value("files/lastFolder").toString();
    return QFileInfo(f).isDir() ? f : exportFolder();
}

void PasswordsApp::setLastFolder(const QString &folder)
{
    if (QFileInfo(folder).isDir()) m_settings.setValue("files/lastFolder", folder);
}

QVariantMap PasswordsApp::windowState() const
{
    return {{"width", qBound(760, m_settings.value("window/width", 1180).toInt(), 4000)},
            {"height", qBound(500, m_settings.value("window/height", 780).toInt(), 3000)},
            {"maximized", m_settings.value("window/maximized", false).toBool()}};
}

void PasswordsApp::saveWindowState(int width, int height, bool maximized)
{
    m_settings.setValue("window/maximized", maximized);
    if (!maximized && width > 0 && height > 0) {
        m_settings.setValue("window/width", width);
        m_settings.setValue("window/height", height);
    }
}
