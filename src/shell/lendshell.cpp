// SPDX-License-Identifier: GPL-3.0-or-later
#include "lendshell.h"

#include "drivemounts.h"
#include "foldername.h"
#include "lendinfo.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QDebug>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QPointer>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QtConcurrent>

#include <algorithm>
#include <memory>

#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

namespace
{
LendDesk *s_desk = nullptr;
bool sampled() { return qEnvironmentVariableIsSet("ZIRAH_LEND_SAMPLE"); }

// ---- The owner's keyring (Zirah's Secret Service): a Partner's kept desktop's key ----
struct LendSecret
{
    QDBusObjectPath session;
    QByteArray parameters;
    QByteArray value;
    QString contentType;
};
using LendSecrets = QMap<QDBusObjectPath, LendSecret>;
using LendAttributes = QMap<QString, QString>;
}   // namespace
Q_DECLARE_METATYPE(LendSecret)
Q_DECLARE_METATYPE(LendSecrets)

static QDBusArgument &operator<<(QDBusArgument &a, const LendSecret &s)
{
    a.beginStructure();
    a << s.session << s.parameters << s.value << s.contentType;
    a.endStructure();
    return a;
}
static const QDBusArgument &operator>>(const QDBusArgument &a, LendSecret &s)
{
    a.beginStructure();
    a >> s.session >> s.parameters >> s.value >> s.contentType;
    a.endStructure();
    return a;
}

namespace
{
const QString kSecrets = QStringLiteral("org.freedesktop.secrets");
const QString kRoot = QStringLiteral("/org/freedesktop/secrets");
const QString kServiceIface = QStringLiteral("org.freedesktop.Secret.Service");
const QString kSchema = QStringLiteral("org.zirah.Lend.Kept");

QDBusMessage secrets(const QString &path, const QString &iface, const QString &method, const QVariantList &args)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kSecrets, path, iface, method);
    m.setArguments(args);
    return QDBusConnection::sessionBus().call(m, QDBus::Block, 4000);
}

QDBusObjectPath openSession()
{
    const QDBusMessage r = secrets(kRoot, kServiceIface, QStringLiteral("OpenSession"), {QStringLiteral("plain"), QVariant::fromValue(QDBusVariant(QString()))});
    if (r.type() != QDBusMessage::ReplyMessage || r.arguments().size() < 2) return {};
    return r.arguments().at(1).value<QDBusObjectPath>();
}

void closeSession(const QDBusObjectPath &session)
{
    secrets(session.path(), QStringLiteral("org.freedesktop.Secret.Session"), QStringLiteral("Close"), {});
}

QList<QDBusObjectPath> findItems(const LendAttributes &attributes)
{
    const QDBusMessage r = secrets(kRoot, kServiceIface, QStringLiteral("SearchItems"), {QVariant::fromValue(attributes)});
    if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) return {};
    return qdbus_cast<QList<QDBusObjectPath>>(r.arguments().first());   // (the unlocked ones)
}

// The kept desktop's key as the keyring has it (hex), found by the kept desktop's id, else its name; "" when it isn't there
QString readKeptKey(const QString &keptId, const QString &name)
{
    QList<QDBusObjectPath> items;
    if (!keptId.isEmpty()) items = findItems({{QStringLiteral("xdg:schema"), kSchema}, {QStringLiteral("zirah-lend-kept"), keptId}});
    if (items.isEmpty() && !name.isEmpty()) items = findItems({{QStringLiteral("xdg:schema"), kSchema}, {QStringLiteral("zirah-lend-name"), name}});
    if (items.isEmpty()) return {};
    const QDBusObjectPath session = openSession();
    if (session.path().isEmpty()) return {};
    const QDBusMessage r = secrets(kRoot, kServiceIface, QStringLiteral("GetSecrets"), {QVariant::fromValue(items.mid(0, 1)), QVariant::fromValue(session)});
    closeSession(session);
    if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) return {};
    LendSecrets got = qdbus_cast<LendSecrets>(r.arguments().first());
    if (got.isEmpty()) return {};
    QByteArray value = got.first().value;
    const QString hex = QString::fromLatin1(value).trimmed();
    value.fill('\0');
    for (auto it = got.begin(); it != got.end(); ++it) it->value.fill('\0');
    return hex;
}

// Into the owner's login keyring: item "Kept desktop for Jo", found again by its id (or the name)
bool storeKeptKey(const QString &keptId, const QString &name, const QString &hex)
{
    const QDBusObjectPath session = openSession();
    if (session.path().isEmpty()) return false;
    LendSecret secret{session, {}, hex.toLatin1(), QStringLiteral("text/plain")};
    const LendAttributes attributes{{QStringLiteral("xdg:schema"), kSchema},
                                    {QStringLiteral("zirah-lend-kept"), keptId.isEmpty() ? name : keptId},
                                    {QStringLiteral("zirah-lend-name"), name}};
    const QVariantMap props{{QStringLiteral("org.freedesktop.Secret.Item.Label"), LendDesk::tr("Kept desktop for %1").arg(name)},
                            {QStringLiteral("org.freedesktop.Secret.Item.Attributes"), QVariant::fromValue(attributes)}};
    const QDBusMessage r = secrets(QStringLiteral("/org/freedesktop/secrets/aliases/default"), QStringLiteral("org.freedesktop.Secret.Collection"),
                                   QStringLiteral("CreateItem"), {props, QVariant::fromValue(secret), true});
    secret.value.fill('\0');
    closeSession(session);
    // (item "/" and a prompt: the collection was locked, nothing was made)
    if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) {
        qWarning() << "zirah-shell: lend: the kept desktop's key wasn't kept:" << r.errorMessage();
        return false;
    }
    return r.arguments().first().value<QDBusObjectPath>().path() != QLatin1String("/");
}

// The owner's keyring locked (src/keyring, LockAll): its passwords encrypted again, their keys out of memory. "" or why not
QString lockKeyring()
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Keyring"), QStringLiteral("/org/zirah/Keyring"),
                                                    QStringLiteral("org.zirah.Keyring"), QStringLiteral("LockAll"));
    const QDBusMessage r = QDBusConnection::sessionBus().call(m, QDBus::Block, 5000);
    if (r.type() == QDBusMessage::ReplyMessage) return {};
    // No keyring running at all: nothing of it is in memory
    if (r.errorName() == QLatin1String("org.freedesktop.DBus.Error.ServiceUnknown")) return {};
    qWarning() << "zirah-shell: lend: the keyring didn't lock:" << r.errorName() << r.errorMessage();
    return r.errorMessage().isEmpty() ? r.errorName() : r.errorMessage();
}

// Zirah's lock screen is up for this account (as clipboard.cpp and security.cpp look)
bool screenLocked()
{
    const QDir proc(QStringLiteral("/proc"));
    const uint me = ::getuid();
    for (const QString &pid : proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (!pid.front().isDigit() || QFileInfo(proc.filePath(pid)).ownerId() != me) continue;
        QFile comm(proc.filePath(pid) + QStringLiteral("/comm"));
        if (!comm.open(QIODevice::ReadOnly)) continue;
        const QByteArray name = comm.readAll().trimmed();
        if (name == "zirah-lock" || name == "swaylock") return true;
    }
    return false;
}

QString userName()
{
    if (const passwd *pw = ::getpwuid(::getuid())) return QString::fromLocal8Bit(pw->pw_name);
    return qEnvironmentVariable("USER");
}

QString rememberedPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/lend.json");
}

// ---- The borrower's things: what they saved in their folders and their home ----
struct Counted
{
    QVariantList items;
    qint64 bytes = 0;
};

qint64 sizeOf(const QFileInfo &fi)
{
    if (fi.isSymLink()) return 0;
    if (!fi.isDir()) return fi.size();
    qint64 n = 0;
    QDirIterator it(fi.absoluteFilePath(), QDir::Files | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        if (!it.fileInfo().isSymLink()) n += it.fileInfo().size();
    }
    return n;
}

dev_t deviceOf(const QString &path)
{
    struct stat st;
    return ::lstat(QFile::encodeName(path).constData(), &st) == 0 ? st.st_dev : dev_t(-1);
}

Counted countThings(const QString &home)
{
    Counted c;
    const dev_t own = deviceOf(home);
    QStringList folders;
    for (const auto where : {QStandardPaths::DesktopLocation, QStandardPaths::DocumentsLocation, QStandardPaths::DownloadLocation,
                             QStandardPaths::PicturesLocation, QStandardPaths::MusicLocation, QStandardPaths::MoviesLocation}) {
        const QString path = QStandardPaths::writableLocation(where);
        if (path.startsWith(home + QLatin1Char('/')) && !folders.contains(path)) folders << path;
    }
    auto add = [&c](const QFileInfo &fi) {
        // (a folder with no file in it isn't a thing of theirs: the empty
        // Public and Templates every home starts with, say)
        if (fi.isDir()) {
            QDirIterator files(fi.absoluteFilePath(), QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
            bool any = false;
            while (!any && files.hasNext()) any = !files.nextFileInfo().isSymLink();
            if (!any) return;
        }
        const qint64 bytes = sizeOf(fi);
        c.items << QVariantMap{{QStringLiteral("path"), fi.absoluteFilePath()}, {QStringLiteral("name"), fi.fileName()},
                               {QStringLiteral("folder"), fi.isDir()}, {QStringLiteral("bytes"), bytes},
                               {QStringLiteral("when"), fi.lastModified().toSecsSinceEpoch()}};
        c.bytes += bytes;
    };
    for (const QString &f : std::as_const(folders))
        for (const QFileInfo &fi : QDir(f).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot, QDir::Time))
            if (!fi.isSymLink() && deviceOf(fi.absoluteFilePath()) == own) add(fi);
    // Loose files in the home, and folders of their own there (not the folder a Partner only looks at: another mount)
    for (const QFileInfo &fi : QDir(home).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot, QDir::Time)) {
        if (fi.isSymLink() || folders.contains(fi.absoluteFilePath())) continue;
        if (fi.isDir() && (deviceOf(fi.absoluteFilePath()) != own || !fi.isWritable())) continue;
        add(fi);
    }
    std::stable_sort(c.items.begin(), c.items.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value(QStringLiteral("when")).toLongLong() > b.toMap().value(QStringLiteral("when")).toLongLong();
    });
    if (c.items.size() > 200) c.items = c.items.mid(0, 200);
    return c;
}

// Apps they installed themselves (Flatpak --user, apps of their own boxes)
int ownApps(const QString &home)
{
    int n = int(QDir(home + QStringLiteral("/.local/share/flatpak/app")).entryList(QDir::Dirs | QDir::NoDotAndDotDot).size());
    n += int(QDir(home + QStringLiteral("/.local/share/applications")).entryList({QStringLiteral("*.desktop")}, QDir::Files).size());
    return n;
}

// A name for the copy that isn't taken there yet: "Notes.odt", then "Notes (2).odt"
QString freeName(const QString &folder, const QString &name)
{
    QString candidate = folder + QLatin1Char('/') + name;
    const QFileInfo fi(name);
    const QString base = fi.completeBaseName(), suffix = fi.suffix();
    for (int i = 2; QFileInfo::exists(candidate) && i < 1000; ++i)
        candidate = folder + QLatin1Char('/') + base + QStringLiteral(" (%1)").arg(i) + (suffix.isEmpty() || fi.isDir() ? QString() : QLatin1Char('.') + suffix);
    return candidate;
}

// Copies a file or a folder whole; "" or why not
QString copyTree(const QString &from, const QString &to)
{
    const QFileInfo fi(from);
    if (fi.isSymLink()) return {};
    if (fi.isDir()) {
        if (!QDir().mkpath(to)) return LendDesk::tr("A folder couldn’t be made on the stick.");
        for (const QFileInfo &child : QDir(from).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System)) {
            const QString why = copyTree(child.absoluteFilePath(), to + QLatin1Char('/') + child.fileName());
            if (!why.isEmpty()) return why;
        }
        return {};
    }
    if (!QFile::copy(from, to)) return LendDesk::tr("“%1” didn’t copy. Is the stick full?").arg(fi.fileName());
    return {};
}
}   // namespace

LendDesk::LendDesk(QObject *parent) : QObject(parent)
{
    if (!s_desk) s_desk = this;
    qDBusRegisterMetaType<LendSecret>();
    qDBusRegisterMetaType<LendSecrets>();
    qDBusRegisterMetaType<LendAttributes>();
    LendInfo *lend = LendInfo::instance() ? LendInfo::instance() : LendInfo::create(nullptr, nullptr);
    connect(lend, &LendInfo::statusChanged, this, &LendDesk::statusChanged);
    connect(lend, &LendInfo::started, this, &LendDesk::onStarted);
    connect(lend, &LendInfo::failed, this, &LendDesk::onFailed);
    connect(lend, &LendInfo::switched, this, [this] {
        if (m_waiting != Waiting::Switch) return;
        // The borrower's desktop is up on its own terminal: this one waits, locked
        m_waiting = Waiting::Nothing;
        setPhase(QString());
        setFace(QString());
    });
    connect(lend, &LendInfo::noteReady, this, [this](const QString &id, const QVariantMap &note) {
        if (note.isEmpty()) return;
        m_noteId = id;
        m_note = note;
        m_deciding = false;
        emit noteChanged();
        setFace(QStringLiteral("note"));
    });
    connect(lend, &LendInfo::decided, this, [this](const QString &id) {
        if (id != m_noteId) return;
        m_waiting = Waiting::Nothing;
        m_deciding = false;
        m_noteId.clear();
        m_note.clear();
        emit noteChanged();
        if (m_face == QLatin1String("note")) setFace(QString());
    });
    m_lockWatch.setInterval(250);
    connect(&m_lockWatch, &QTimer::timeout, this, [this] {
        if (sampled() || screenLocked()) {
            m_lockWatch.stop();
            lockedNow();
        } else if (++m_lockTicks > 80) {   // 20 s
            m_lockWatch.stop();
            fail(tr("The screen didn’t lock, so the computer wasn’t lent. Nothing changed."));
        }
    });
    m_stickWatch.setInterval(3000);
    connect(&m_stickWatch, &QTimer::timeout, this, &LendDesk::refreshSticks);
    m_seen.setInterval(5 * 60 * 1000);
    connect(&m_seen, &QTimer::timeout, this, &LendDesk::noteSeen);
    readRemembered();
    QTimer::singleShot(0, this, &LendDesk::statusChanged);
    if (const QString what = qEnvironmentVariable("ZIRAH_SHELL_PICTURE_LEND"); !what.isEmpty())
        QTimer::singleShot(300, this, [this, what] { sample(what); });
}

LendDesk *LendDesk::instance() { return s_desk; }

LendDesk *LendDesk::create(QQmlEngine *, QJSEngine *)
{
    // (one Lend for QML and C++ alike: LendInfo::create makes it, whichever asks first)
    if (!s_desk) s_desk = new LendDesk(QCoreApplication::instance());
    QQmlEngine::setObjectOwnership(s_desk, QQmlEngine::CppOwnership);
    return s_desk;
}

bool LendDesk::wanted() const
{
    const LendInfo *l = LendInfo::instance();
    return !m_face.isEmpty() || !m_phase.isEmpty()
           || (l && (l->borrower() || l->owner() || !l->status().value(QStringLiteral("backId")).toString().isEmpty()));
}

void LendDesk::setFace(const QString &face)
{
    if (m_face == face) return;
    m_face = face;
    if (face == QLatin1String("giveback")) {
        refreshSticks();
        m_stickWatch.start();
    } else {
        m_stickWatch.stop();
    }
    emit faceChanged();
    checkWanted();
}

void LendDesk::checkWanted()
{
    if (wanted() == m_wasWanted) return;
    m_wasWanted = wanted();
    emit wantedChanged();
}

void LendDesk::setPhase(const QString &phase)
{
    if (m_phase == phase) return;
    m_phase = phase;
    emit phaseChanged();
    checkWanted();
}

void LendDesk::setProblem(const QString &why)
{
    if (m_problem == why) return;
    m_problem = why;
    emit problemChanged();
}

void LendDesk::statusChanged()
{
    LendInfo *l = LendInfo::instance();
    if (!l) return;
    const QVariantMap s = l->status();
    const QString state = l->state();
    const QString id = s.value(QStringLiteral("id")).toString();
    if (l->borrower()) {
        if (!id.isEmpty() && m_remembered.value(QStringLiteral("lending")).toString() != id) {
            // A new lending: what was written down last time is "before" now (a kept Partner's home keeps it)
            if (m_remembered.contains(QStringLiteral("seen")))
                m_remembered.insert(QStringLiteral("before"), QVariantMap{{QStringLiteral("when"), m_remembered.value(QStringLiteral("seen"))},
                                                                          {QStringLiteral("apps"), m_remembered.value(QStringLiteral("apps"))},
                                                                          {QStringLiteral("files"), m_remembered.value(QStringLiteral("files"))}});
            remember(QStringLiteral("lending"), id);
        }
        const bool here = state == QLatin1String("lent") || state == QLatin1String("restarted");
        if (here && !id.isEmpty()) {
            if (s.value(QStringLiteral("returning")).toBool()) {
                if (m_remembered.value(QStringLiteral("welcome")).toString() != id && !m_welcome.value(QStringLiteral("shown")).toBool()) {
                    QVariantMap w = m_remembered.value(QStringLiteral("before")).toMap();
                    w.insert(QStringLiteral("shown"), true);
                    m_welcome = w;
                    emit welcomeChanged();
                }
            } else if (m_remembered.value(QStringLiteral("hello")).toString() != id && m_face.isEmpty()) {
                setFace(QStringLiteral("hello"));
            }
            if (!m_seen.isActive()) {
                m_seen.start();
                QTimer::singleShot(60 * 1000, this, &LendDesk::noteSeen);
            }
        }
        // Given back (or the time ran out): the lock is up, the sheet has done its part
        if (m_face == QLatin1String("giveback") && state != QLatin1String("lent")) setFace(QString());
    } else if (m_phase.isEmpty()) {
        // The owner's note, once back (or still waiting from before: backId)
        const QString back = state == QLatin1String("back") && l->owner() ? id : s.value(QStringLiteral("backId")).toString();
        if (!back.isEmpty() && !m_fetched.contains(back)) {
            m_fetched.insert(back);
            l->fetchNote(back);
        }
    }
    checkWanted();
}

QVariantList LendDesk::folders() const
{
    QVariantList out;
    const QString home = QDir::homePath();
    const QList<QPair<QStandardPaths::StandardLocation, QString>> places{
        {QStandardPaths::PicturesLocation, tr("Photos")}, {QStandardPaths::MusicLocation, QString()}, {QStandardPaths::MoviesLocation, QString()},
        {QStandardPaths::DocumentsLocation, QString()}, {QStandardPaths::DownloadLocation, QString()}};
    for (const auto &[where, name] : places) {
        const QString path = QStandardPaths::writableLocation(where);
        if (path.isEmpty() || path == home || !QFileInfo(path).isDir()) continue;
        out << QVariantMap{{QStringLiteral("path"), path}, {QStringLiteral("name"), name.isEmpty() ? QFileInfo(path).fileName() : name}};
    }
    return out;
}

QString LendDesk::home() const { return QDir::homePath(); }

QVariantList LendDesk::languages() const
{
    QStringList codes{QStringLiteral("en_GB"), QStringLiteral("en_US")};
    for (const QFileInfo &fi : QDir(QStringLiteral("/usr/share/zirah/translations")).entryInfoList({QStringLiteral("zirah_*.qm")}, QDir::Files)) {
        QString code = fi.completeBaseName().mid(6);
        if (code.isEmpty() || code.startsWith(QLatin1String("en"))) continue;
        if (!code.contains(QLatin1Char('_'))) code = QLocale(code).name();
        if (!codes.contains(code)) codes << code;
    }
    QVariantList out;
    for (const QString &code : std::as_const(codes)) {
        const QLocale loc(code);
        QString label = code == QLatin1String("en_GB") ? QStringLiteral("English (UK)")
                      : code == QLatin1String("en_US") ? QStringLiteral("English (US)") : loc.nativeLanguageName();
        if (label.isEmpty()) continue;
        label[0] = label[0].toUpper();
        out << QVariantMap{{QStringLiteral("code"), code}, {QStringLiteral("label"), label}};
    }
    // (English first, then the others by name)
    if (out.size() > 2)
        std::stable_sort(out.begin() + 2, out.end(), [](const QVariant &a, const QVariant &b) {
            return QString::localeAwareCompare(a.toMap().value(QStringLiteral("label")).toString(), b.toMap().value(QStringLiteral("label")).toString()) < 0;
        });
    return out;
}

QString LendDesk::sizeText(qint64 bytes) const
{
    const QLocale l;
    if (bytes < 1000 * 1000) return tr("%1 KB").arg(l.toString(qMax<qint64>(1, (bytes + 500) / 1000)));
    if (bytes < qint64(1000) * 1000 * 1000) return tr("%1 MB").arg(l.toString((bytes + 500000) / 1000000));
    const double gb = double(bytes) / 1e9;
    return tr("%1 GB").arg(gb < 10 ? l.toString(gb, 'f', 1) : l.toString(qint64(gb + 0.5)));
}

// ---- the owner's ----

void LendDesk::openSheet(const QString &start)
{
    LendInfo *l = LendInfo::instance();
    if (!l || l->borrower() || l->active() || userName() == QLatin1String("zirah-guest")) return;
    // A note still waits for its choices: that first
    if (!m_note.isEmpty()) {
        setFace(QStringLiteral("note"));
        return;
    }
    if (!m_phase.isEmpty() && m_phase != QLatin1String("failed")) return;
    setPhase(QString());
    setProblem(QString());
    l->clearProblem();
    l->refreshKept();
    m_plan.clear();
    if (start == QLatin1String("repair")) m_plan = QVariantMap{{QStringLiteral("kind"), QStringLiteral("others")}, {QStringLiteral("preset"), QStringLiteral("repair")}};
    emit phaseChanged();
    setFace(QStringLiteral("sheet"));
}

void LendDesk::openNote(const QString &id)
{
    static const QRegularExpression form(QStringLiteral("^\\d{8}-\\d{6}$"));
    LendInfo *l = LendInfo::instance();
    if (!l || l->borrower() || !form.match(id).hasMatch()) return;
    if (!m_phase.isEmpty() && m_phase != QLatin1String("failed")) return;   // (lending just now)
    if (id == m_noteId && !m_note.isEmpty()) {
        setFace(QStringLiteral("note"));
        return;
    }
    // (a note still waiting for its choices comes first)
    if (!m_note.isEmpty()) {
        setFace(QStringLiteral("note"));
        return;
    }
    m_fetched.insert(id);
    l->fetchNote(id);
}

void LendDesk::closeFace()
{
    if (m_face == QLatin1String("switching") && m_phase != QLatin1String("failed") && !m_phase.isEmpty()) return;   // (it can't be stopped halfway)
    if (m_face == QLatin1String("switching")) setPhase(QString());
    setFace(QString());
}

void LendDesk::lend(const QVariantMap &plan, const QString &password)
{
    LendInfo *l = LendInfo::instance();
    if (!l || l->busy() || (!m_phase.isEmpty() && m_phase != QLatin1String("failed"))) return;
    setProblem(QString());
    l->clearProblem();
    // (a list from QML goes on the bus as "av", which zirah-lendd reads as no sites at all: as strings,
    // and the end time as a whole number)
    QVariantMap sent = plan;
    if (sent.contains(QStringLiteral("sites"))) sent.insert(QStringLiteral("sites"), plan.value(QStringLiteral("sites")).toStringList());
    sent.insert(QStringLiteral("until"), qint64(plan.value(QStringLiteral("until")).toDouble()));
    m_plan = sent;
    m_keyringLocked = m_appsLocked = false;
    m_switchTries = 0;
    m_pendingKey.clear();
    // A Partner lent to again: their kept desktop's key comes from the keyring, before it locks
    QString keptKey;
    const QString keptId = plan.value(QStringLiteral("keptId")).toString();
    if (!keptId.isEmpty() && !sampled()) {
        keptKey = readKeptKey(keptId, plan.value(QStringLiteral("name")).toString());
        if (keptKey.isEmpty()) {
            setProblem(tr("The key to %1’s kept desktop isn’t in your keyring. Lend a fresh desktop (switch off “Keep %1’s desktop for next time”), or remove the kept one in Security Center › Lending.")
                           .arg(plan.value(QStringLiteral("name")).toString()));
            return;
        }
    }
    setPhase(QStringLiteral("starting"));
    setFace(QStringLiteral("switching"));
    m_waiting = Waiting::Start;
    l->start(sent, password, keptKey);
    keptKey.fill(QLatin1Char('0'));
}

void LendDesk::onStarted(const QString &, const QString &newKey)
{
    if (m_waiting != Waiting::Start) return;
    m_waiting = Waiting::Nothing;
    if (!newKey.isEmpty()) keepKey(newKey);
    else lockAndSwitch();
}

// A new kept desktop's key goes into the owner's keyring before it locks, under the kept desktop's id
// (zirah-lendd publishes it as status.keptId once the space is made)
static QString publishedKeptId()
{
    static const QRegularExpression form(QStringLiteral("^[0-9a-f]{8,32}$"));
    const QString id = LendInfo::instance() ? LendInfo::instance()->status().value(QStringLiteral("keptId")).toString() : QString();
    return form.match(id).hasMatch() ? id : QString();
}

void LendDesk::keepKey(const QString &newKey)
{
    setPhase(QStringLiteral("keeping"));
    m_pendingKey = newKey;
    LendInfo *l = LendInfo::instance();
    const QString name = m_plan.value(QStringLiteral("name")).toString();
    auto store = [this, name] {
        if (m_phase != QLatin1String("keeping") || m_pendingKey.isEmpty()) return;
        // (no id after 3 s: kept by the name, as readKeptKey finds it too)
        const bool kept = sampled() || storeKeptKey(publishedKeptId(), name, m_pendingKey);
        m_pendingKey.fill(QLatin1Char('0'));
        m_pendingKey.clear();
        if (!kept) {
            fail(tr("Zirah couldn’t put the key to %1’s desktop in your keyring, so nothing was lent. Open Passwords to see that your keyring is unlocked, then try again.").arg(name));
            return;
        }
        lockAndSwitch();
    };
    if (!publishedKeptId().isEmpty() || sampled()) {
        store();
        return;
    }
    // Its status can come a moment after Start's answer
    auto once = std::make_shared<QMetaObject::Connection>();
    *once = connect(l, &LendInfo::statusChanged, this, [once, store] {
        if (publishedKeptId().isEmpty()) return;
        QObject::disconnect(*once);
        store();
    });
    QTimer::singleShot(3000, this, [once, store] { QObject::disconnect(*once); store(); });
}

void LendDesk::lockAndSwitch()
{
    setPhase(QStringLiteral("locking"));
    if (!sampled()) {
        const QString why = lockKeyring();
        if (!why.isEmpty()) {
            fail(tr("Your keyring didn’t lock, so the computer wasn’t lent. Nothing changed."));
            return;
        }
    }
    m_keyringLocked = true;
    emit phaseChanged();
    // The apps wait behind the lock screen; the service switches only once it's up
    if (!sampled()) QProcess::startDetached(QStringLiteral("loginctl"), {QStringLiteral("lock-session")});
    m_lockTicks = 0;
    m_lockWatch.start();
}

void LendDesk::lockedNow()
{
    m_appsLocked = true;
    setPhase(QStringLiteral("switching"));
    emit phaseChanged();
    // (a moment for the lock to cover every screen before the service looks)
    QTimer::singleShot(700, this, &LendDesk::trySwitch);
}

void LendDesk::trySwitch()
{
    if (m_phase != QLatin1String("switching")) return;
    LendInfo *l = LendInfo::instance();
    if (!l) return;
    ++m_switchTries;
    m_waiting = Waiting::Switch;
    l->switchNow();
}

void LendDesk::onFailed(const QString &why)
{
    switch (m_waiting) {
    case Waiting::Start:
        // Not lent (the password, a check): back to the sheet, which shows why
        m_waiting = Waiting::Nothing;
        setPhase(QString());
        setFace(QStringLiteral("sheet"));
        break;
    case Waiting::Switch:
        m_waiting = Waiting::Nothing;
        // The lock may still be coming up: the service looks again a moment later
        if (m_switchTries < 12) QTimer::singleShot(700, this, &LendDesk::trySwitch);
        else fail(why);
        break;
    case Waiting::Decide:
        m_waiting = Waiting::Nothing;
        m_deciding = false;
        emit noteChanged();
        break;
    case Waiting::Nothing:
        break;
    }
}

// It didn't happen: nothing is unlocked (the person unlocks their own screen), the service undoes what it made
void LendDesk::fail(const QString &why)
{
    m_lockWatch.stop();
    m_waiting = Waiting::Nothing;
    setProblem(why);
    setPhase(QStringLiteral("failed"));
    setFace(QStringLiteral("switching"));
    if (LendInfo *l = LendInfo::instance(); l && !sampled()) l->cancel();
}

void LendDesk::decide(const QVariantMap &choices)
{
    LendInfo *l = LendInfo::instance();
    if (!l || m_noteId.isEmpty() || m_deciding) return;
    m_deciding = true;
    emit noteChanged();
    m_waiting = Waiting::Decide;
    l->decide(m_noteId, choices);
}

// ---- the borrower's ----

void LendDesk::readRemembered()
{
    QFile f(rememberedPath());
    if (f.open(QIODevice::ReadOnly)) m_remembered = QJsonDocument::fromJson(f.read(1 << 16)).object().toVariantMap();
}

void LendDesk::remember(const QString &key, const QVariant &value)
{
    m_remembered.insert(key, value);
    if (sampled()) return;
    QDir().mkpath(QFileInfo(rememberedPath()).path());
    QSaveFile f(rememberedPath());
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(QJsonObject::fromVariantMap(m_remembered)).toJson(QJsonDocument::Compact));
        f.commit();
    }
}

// Written down now and then while lent: a Partner's kept desktop says "as you left it on 20 Dec: 5 apps, 14 files" next time
void LendDesk::noteSeen()
{
    LendInfo *l = LendInfo::instance();
    if (!l || !l->borrower()) {
        m_seen.stop();
        return;
    }
    m_remembered.insert(QStringLiteral("apps"), ownApps(home()));
    m_remembered.insert(QStringLiteral("files"), thingsCount());
    remember(QStringLiteral("seen"), QDateTime::currentSecsSinceEpoch());
    refreshThings();
}

void LendDesk::helloDone()
{
    if (LendInfo *l = LendInfo::instance()) remember(QStringLiteral("hello"), l->status().value(QStringLiteral("id")).toString());
    if (m_face == QLatin1String("hello")) setFace(QString());
}

void LendDesk::welcomeDone()
{
    if (LendInfo *l = LendInfo::instance()) remember(QStringLiteral("welcome"), l->status().value(QStringLiteral("id")).toString());
    m_welcome.insert(QStringLiteral("shown"), false);
    emit welcomeChanged();
}

void LendDesk::openGiveBack()
{
    LendInfo *l = LendInfo::instance();
    if (!l || !l->borrower()) return;
    refreshThings();
    setFace(QStringLiteral("giveback"));
}

void LendDesk::refreshThings()
{
    if (m_counting) return;
    m_counting = true;
    auto *w = new QFutureWatcher<Counted>(this);
    connect(w, &QFutureWatcher<Counted>::finished, this, [this, w] {
        const Counted c = w->result();
        w->deleteLater();
        m_counting = false;
        if (c.items == m_things && c.bytes == m_thingsBytes) return;
        m_things = c.items;
        m_thingsBytes = c.bytes;
        emit thingsChanged();
    });
    w->setFuture(QtConcurrent::run(countThings, home()));
}

void LendDesk::refreshSticks()
{
    if (sampled() && !m_sticks.isEmpty()) return;
    QVariantList out;
    for (const QStorageInfo &v : zirah::drivesBelow(zirah::driveFolders(userName()))) {
        if (v.isReadOnly() || !v.isValid() || !v.isReady()) continue;
        QString name = v.displayName();
        if (name.isEmpty() || name == v.rootPath()) name = QFileInfo(v.rootPath()).fileName();
        out << QVariantMap{{QStringLiteral("path"), v.rootPath()}, {QStringLiteral("name"), name}, {QStringLiteral("bytes"), v.bytesTotal()},
                           {QStringLiteral("free"), v.bytesAvailable()}};
    }
    if (out == m_sticks) return;
    m_sticks = out;
    emit sticksChanged();
}

void LendDesk::copyToStick(const QStringList &paths, const QString &stick)
{
    if (m_copying || stick.isEmpty()) return;
    const QString own = home() + QLatin1Char('/');
    QStringList todo;
    for (const QString &p : paths)
        if (p.startsWith(own) && !m_copied.contains(p) && QFileInfo::exists(p)) todo << p;
    if (todo.isEmpty()) return;
    // Into "Alex’s things" on the stick, beside whatever else is on it
    QString name = LendInfo::instance() ? LendInfo::instance()->name() : QString();
    if (name.isEmpty()) name = userName();
    // A folder's name: without the direction marks the translation puts round the name (foldername.h)
    QString folderName = lend::folderName(tr("%1’s things").arg(name));
    if (folderName.isEmpty()) folderName = lend::folderName(name);
    if (folderName.isEmpty()) return;
    const QString folder = stick + QLatin1Char('/') + folderName;
    m_copying = true;
    m_copyDone = 0;
    m_copyTotal = int(todo.size());
    m_copyProblem.clear();
    emit copyChanged();
    QPointer<LendDesk> self(this);
    (void)QtConcurrent::run([self, todo, folder] {
        QString why;
        if (!QDir().mkpath(folder)) why = LendDesk::tr("Nothing can be written on that stick.");
        for (const QString &p : todo) {
            if (!why.isEmpty()) break;
            why = copyTree(p, freeName(folder, QFileInfo(p).fileName()));
            ::sync();
            if (why.isEmpty())
                QMetaObject::invokeMethod(qApp, [self, p] {
                    if (!self) return;
                    self->m_copied << p;
                    ++self->m_copyDone;
                    emit self->copyChanged();
                }, Qt::QueuedConnection);
        }
        QMetaObject::invokeMethod(qApp, [self, why] {
            if (!self) return;
            self->m_copying = false;
            self->m_copyProblem = why;
            self->m_copyTotal = 0;
            emit self->copyChanged();
        }, Qt::QueuedConnection);
    });
}

// ---- pictures ----

void LendDesk::sample(const QString &what)
{
    LendInfo *l = LendInfo::instance();
    const QString face = what.section(QLatin1Char(':'), 0, 0);
    const QString detail = what.section(QLatin1Char(':'), 1);
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    if (face == QLatin1String("sheet")) {
        const bool kind = QStringList{QStringLiteral("friend"), QStringLiteral("child"), QStringLiteral("partner"), QStringLiteral("others")}.contains(detail);
        const QString k = kind ? detail : QStringLiteral("friend");
        const QString name = k == QLatin1String("child") ? QStringLiteral("Mia") : k == QLatin1String("partner") ? QStringLiteral("Jo")
                           : k == QLatin1String("others") ? QStringLiteral("FixIt Repairs") : QStringLiteral("Alex");
        m_plan = QVariantMap{{QStringLiteral("kind"), k}, {QStringLiteral("name"), name}};
        // ("sheet:repair": as search's "repair" opens it)
        if (detail == QLatin1String("repair")) m_plan = QVariantMap{{QStringLiteral("kind"), QStringLiteral("others")}, {QStringLiteral("preset"), QStringLiteral("repair")}};
        emit phaseChanged();
        if (detail == QLatin1String("problem")) setProblem(tr("That isn’t your password."));
        setFace(QStringLiteral("sheet"));
    } else if (face == QLatin1String("switching")) {
        m_plan = QVariantMap{{QStringLiteral("kind"), QStringLiteral("friend")}, {QStringLiteral("name"), QStringLiteral("Alex")},
                             {QStringLiteral("until"), now + 3600}, {QStringLiteral("internet"), true}, {QStringLiteral("homeDevices"), false},
                             {QStringLiteral("wifi"), true}, {QStringLiteral("installs"), true}};
        m_keyringLocked = m_appsLocked = true;
        setPhase(detail == QLatin1String("failed") ? QStringLiteral("failed") : QStringLiteral("switching"));
        if (detail == QLatin1String("failed")) setProblem(tr("Your keyring didn’t lock, so the computer wasn’t lent. Nothing changed."));
        emit phaseChanged();
        setFace(QStringLiteral("switching"));
    } else if (face == QLatin1String("note")) {
        if (l) l->fetchNote(QStringLiteral("sample"));
    } else if (face == QLatin1String("hello")) {
        setFace(QStringLiteral("hello"));
    } else if (face == QLatin1String("card")) {
        setFace(QString());
        refreshThings();
        emit cardWanted();
    } else if (face == QLatin1String("tag")) {
        setFace(QString());
    } else if (face == QLatin1String("warning")) {
        // (zirah-lendd's Warn, as the client hears it)
        setFace(QString());
        // (after the status file is read, which forgets a warning that came before it)
        const int minutes = detail == QLatin1String("1") ? 1 : 10;
        QTimer::singleShot(1500, this, [minutes] {
            if (LendInfo *info = LendInfo::instance()) QMetaObject::invokeMethod(info, "onWarn", Q_ARG(int, minutes));
        });
    } else if (face == QLatin1String("welcome")) {
        setFace(QString());
        m_welcome = QVariantMap{{QStringLiteral("shown"), true}, {QStringLiteral("when"), now - 3 * 86400}, {QStringLiteral("apps"), 5}, {QStringLiteral("files"), 14}};
        emit welcomeChanged();
    } else if (face == QLatin1String("giveback")) {
        m_sticks = QVariantList{QVariantMap{{QStringLiteral("path"), QStringLiteral("/media/sample/USB DISK")}, {QStringLiteral("name"), QStringLiteral("USB DISK")},
                                            {QStringLiteral("bytes"), qint64(32) * 1000 * 1000 * 1000}, {QStringLiteral("free"), qint64(29) * 1000 * 1000 * 1000}}};
        // ("giveback:sticks", "giveback:menu": two sticks, the menu of them open)
        if (!detail.isEmpty())
            m_sticks << QVariantMap{{QStringLiteral("path"), QStringLiteral("/media/sample/PHOTOS")}, {QStringLiteral("name"), QStringLiteral("PHOTOS")},
                                    {QStringLiteral("bytes"), qint64(64) * 1000 * 1000 * 1000}, {QStringLiteral("free"), qint64(4) * 1000 * 1000 * 1000}};
        emit sticksChanged();
        openGiveBack();
        if (detail == QLatin1String("menu")) QTimer::singleShot(900, this, [this] { emit sticksMenuWanted(); });
        // (two of the things copied, as drawn)
        QTimer::singleShot(400, this, [this] {
            for (int i = 0; i < qMin(2, int(m_things.size())); ++i) m_copied << m_things.at(i).toMap().value(QStringLiteral("path")).toString();
            emit copyChanged();
        });
    }
}
