#include "accounts.h"

#include <QJsonArray>
#include <QJsonDocument>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>

#include <grp.h>
#include <pwd.h>
#include <unistd.h>

namespace {
const QString kHelper = QStringLiteral("/usr/libexec/zirah/zirah-users-helper");
const QString kPictures = QStringLiteral("/var/lib/zirah/users");

QSet<QString> membersOf(const char *group)
{
    QSet<QString> out;
    if (const struct group *g = getgrnam(group)) {
        for (char **m = g->gr_mem; m && *m; ++m) out.insert(QString::fromLocal8Bit(*m));
        setpwent();
        while (const passwd *pw = getpwent())
            if (pw->pw_gid == g->gr_gid) out.insert(QString::fromLocal8Bit(pw->pw_name));
        endpwent();
    }
    return out;
}
}   // namespace

Accounts::Accounts(QObject *parent) : QObject(parent) { refresh(); }

void Accounts::refresh()
{
    // Pictures for the docs (ZIRAH_USERS_SAMPLE=file.json, a list of made-up
    // people as below, "me" marking you): never the computer's own accounts
    if (const QString sample = qEnvironmentVariable("ZIRAH_USERS_SAMPLE"); !sample.isEmpty()) {
        QFile f(sample);
        if (f.open(QIODevice::ReadOnly)) m_people = QJsonDocument::fromJson(f.readAll()).array().toVariantList();
        emit changed();
        return;
    }
    const QSet<QString> admins = membersOf("sudo");
    const uid_t myUid = getuid();
    QVariantList people;
    QVariantMap mine;
    // The same people the login screen shows: a home folder, a real shell, never root
    setpwent();
    while (const passwd *pw = getpwent()) {
        if (pw->pw_uid < 1000 || pw->pw_uid >= 60000) continue;
        // A lending's account (src/lend/CONTRACT.md: zlent0…, uids 59000–59099) is
        // the lending's, not a person to make administrator or remove: Users
        // shows it as the lending (UsersPage.qml), Security Center › Lending its desktop
        if (pw->pw_uid >= 59000 && pw->pw_uid <= 59099) continue;
        const QString shell = QString::fromLocal8Bit(pw->pw_shell);
        if (shell.endsWith(QLatin1String("nologin")) || shell.endsWith(QLatin1String("/false"))) continue;
        if (!QString::fromLocal8Bit(pw->pw_dir).startsWith(QLatin1String("/home/"))) continue;
        const QString name = QString::fromLocal8Bit(pw->pw_name);
        QString full = QString::fromLocal8Bit(pw->pw_gecos).section(u',', 0, 0).trimmed();
        if (full.isEmpty()) full = name;
        const QString picture = kPictures + u'/' + name + QStringLiteral(".png");
        const QVariantMap p{{"name", name}, {"fullName", full}, {"initial", full.left(1).toUpper()}, {"admin", admins.contains(name)},
                            {"me", pw->pw_uid == myUid}, {"uid", int(pw->pw_uid)},
                            // logind keeps a folder per logged-in person
                            {"loggedIn", QFileInfo::exists(QStringLiteral("/run/systemd/users/%1").arg(pw->pw_uid))},
                            {"picture", QFileInfo::exists(picture) ? QUrl::fromLocalFile(picture).toString() + QStringLiteral("?") + QString::number(QFileInfo(picture).lastModified().toSecsSinceEpoch()) : QString()}};
        if (pw->pw_uid == myUid) mine = p; else people << p;
    }
    endpwent();
    std::sort(people.begin(), people.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value("fullName").toString().localeAwareCompare(b.toMap().value("fullName").toString()) < 0;
    });
    if (!mine.isEmpty()) people.prepend(mine);
    m_people = people;
    // Who logs in by itself: greetd's initial session
    m_autoLogin.clear();
    QFile cfg(QStringLiteral("/etc/greetd/config.toml"));
    if (cfg.open(QIODevice::ReadOnly | QIODevice::Text)) {
        bool initial = false;
        for (const QString &line : QString::fromUtf8(cfg.readAll()).split(u'\n')) {
            const QString t = line.trimmed();
            if (t.startsWith(u'[')) initial = t == QLatin1String("[initial_session]");
            else if (initial && t.startsWith(QLatin1String("user"))) m_autoLogin = t.section(u'"', 1, 1);
        }
    }
    emit changed();
}

QVariantMap Accounts::me() const
{
    for (const QVariant &v : m_people) if (v.toMap().value("me").toBool()) return v.toMap();
    return {};
}

int Accounts::administrators() const
{
    int n = 0;
    for (const QVariant &v : m_people) if (v.toMap().value("admin").toBool()) ++n;
    return n;
}

QString Accounts::suggestName(const QString &fullName) const
{
    // "Sam Lee" → "sam": the first word, in plain letters
    QString first = fullName.trimmed().section(u' ', 0, 0).normalized(QString::NormalizationForm_KD).toLower();
    QString out;
    for (const QChar c : first) if ((c >= u'a' && c <= u'z') || (c >= u'0' && c <= u'9' && !out.isEmpty())) out += c;
    return out.left(24);
}

QString Accounts::checkName(const QString &name) const
{
    static const QRegularExpression re(QStringLiteral("^[a-z][a-z0-9_-]{0,30}$"));
    if (name.isEmpty()) return tr("Type an account name.");
    if (!re.match(name).hasMatch()) return tr("Small letters and digits only, starting with a letter.");
    if (getpwnam(name.toLocal8Bit().constData())) return tr("“%1” is already taken.").arg(name);
    if (getgrnam(name.toLocal8Bit().constData())) return tr("“%1” is a name the system uses.").arg(name);
    return {};
}

QVariantMap Accounts::strength(const QString &pw) const
{
    // A rough guide; the system's own check (PAM) has the last word
    static const QStringList common{"password", "123456", "12345678", "qwerty", "111111", "iloveyou", "admin", "letmein", "welcome", "zirah"};
    int score = 0;
    if (pw.size() >= 8) ++score;
    if (pw.size() >= 12) ++score;
    if (pw.size() >= 16) ++score;
    int kinds = 0;
    for (const QRegularExpression &re : {QRegularExpression("[a-z]"), QRegularExpression("[A-Z]"), QRegularExpression("[0-9]"), QRegularExpression("[^a-zA-Z0-9]")})
        if (pw.contains(re)) ++kinds;
    if (kinds >= 3) ++score;
    for (const QString &c : common) if (pw.toLower().contains(c)) score = 0;
    if (pw.size() < 8) score = 0;
    static const QStringList words{QT_TR_NOOP("Too short or too common"), QT_TR_NOOP("Weak"), QT_TR_NOOP("Fair"), QT_TR_NOOP("Strong"), QT_TR_NOOP("Very strong")};
    score = qBound(0, score, 4);
    return {{"score", score}, {"words", tr(words.at(score).toUtf8().constData())}};
}

void Accounts::clearError() { m_error.clear(); emit changed(); }

void Accounts::helper(const QString &what, const QStringList &args, const QByteArray &input)
{
    m_busy = true;
    m_error.clear();
    emit changed();
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p, what](int code) {
        p->deleteLater();
        m_busy = false;
        QString why;
        if (code != 0) {
            why = QString::fromUtf8(p->readAllStandardError()).trimmed().section(u'\n', -1);
            // pkexec: the password prompt was dismissed, or it wasn't allowed
            if (code == 126 || code == 127 || why.isEmpty()) why = tr("Nothing changed: that needs an administrator’s password.");
            m_error = why;
        }
        refresh();
        emit done(what, code == 0, why);
    });
    p->start(QStringLiteral("pkexec"), QStringList{kHelper} + args);
    if (!input.isEmpty()) p->write(input);
    p->closeWriteChannel();
}

void Accounts::add(const QString &fullName, const QString &name, bool admin, const QString &password)
{
    if (!checkName(name).isEmpty() || password.isEmpty() || password.contains(u'\n')) return;
    // The password goes in on stdin, never on a command line
    helper(QStringLiteral("add"), {QStringLiteral("add"), name, fullName.simplified().remove(u':').remove(u','), admin ? QStringLiteral("admin") : QStringLiteral("standard")},
           password.toUtf8() + '\n');
}

void Accounts::remove(const QString &name, bool keepFiles)
{
    helper(QStringLiteral("remove"), {QStringLiteral("remove"), name, keepFiles ? QStringLiteral("keep") : QStringLiteral("delete")});
}

void Accounts::setAdmin(const QString &name, bool on)
{
    helper(QStringLiteral("admin"), {QStringLiteral("admin"), name, on ? QStringLiteral("on") : QStringLiteral("off")});
}

void Accounts::setAutoLogin(bool on)
{
    const QString name = me().value("name").toString();
    helper(QStringLiteral("autologin"), {QStringLiteral("autologin"), name, on ? QStringLiteral("on") : QStringLiteral("off")});
}

void Accounts::setPicture(const QString &path)
{
    // Square, 256 px, as PNG: the helper only copies it into place
    const QString file = path.startsWith(QLatin1String("file:")) ? QUrl(path).toLocalFile() : path;
    QImage img(file);
    if (img.isNull()) { m_error = tr("That picture can’t be opened."); emit changed(); return; }
    const int side = qMin(img.width(), img.height());
    img = img.copy((img.width() - side) / 2, (img.height() - side) / 2, side, side).scaled(256, 256, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    // Round, with clear corners, so every screen can show it as it is
    QImage round(256, 256, QImage::Format_ARGB32_Premultiplied);
    round.fill(Qt::transparent);
    {
        QPainter p(&round);
        p.setRenderHint(QPainter::Antialiasing);
        QPainterPath circle;
        circle.addEllipse(0, 0, 256, 256);
        p.setClipPath(circle);
        p.drawImage(0, 0, img);
    }
    img = round;
    const QString tmp = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + QStringLiteral("/zirah-picture.png");
    if (!img.save(tmp, "PNG")) { m_error = tr("That picture can’t be used."); emit changed(); return; }
    helper(QStringLiteral("picture"), {QStringLiteral("picture"), me().value("name").toString(), tmp});
}

void Accounts::changePassword(const QString &oldPassword, const QString &newPassword)
{
    if (oldPassword.contains(u'\n') || newPassword.contains(u'\n')) return;
    m_busy = true;
    m_error.clear();
    emit changed();
    // passwd asks for the current password, then the new one twice, and
    // answers through PAM (which also moves the login keyring)
    auto *p = new QProcess(this);
    p->setProcessChannelMode(QProcess::MergedChannels);
    p->setEnvironment(QProcess::systemEnvironment() << QStringLiteral("LC_ALL=C"));
    connect(p, &QProcess::finished, this, [this, p](int code) {
        p->deleteLater();
        m_busy = false;
        const QString out = QString::fromUtf8(p->readAll());
        QString why;
        if (code != 0) {
            if (out.contains(QLatin1String("Authentication token manipulation error")) || out.contains(QLatin1String("Authentication failure")))
                why = tr("The current password isn’t right.");
            else if (out.contains(QLatin1String("BAD PASSWORD")) || out.contains(QLatin1String("too simple")) || out.contains(QLatin1String("too short"))
                     || out.contains(QLatin1String("is a palindrome")) || out.contains(QLatin1String("too similar")))
                why = tr("The system refused that password: %1").arg(out.section(QLatin1String("BAD PASSWORD:"), 1).section(u'\n', 0, 0).trimmed().isEmpty()
                                                                        ? tr("it’s too simple.") : out.section(QLatin1String("BAD PASSWORD:"), 1).section(u'\n', 0, 0).trimmed());
            else if (out.contains(QLatin1String("not changed")) || out.contains(QLatin1String("unchanged")))
                why = tr("The new password must be different from the old one.");
            else why = tr("The password didn’t change.");
            m_error = why;
        }
        emit changed();
        emit done(QStringLiteral("password"), code == 0, why);
    });
    p->start(QStringLiteral("passwd"), {});
    p->write(oldPassword.toUtf8() + '\n' + newPassword.toUtf8() + '\n' + newPassword.toUtf8() + '\n');
    p->closeWriteChannel();
}
