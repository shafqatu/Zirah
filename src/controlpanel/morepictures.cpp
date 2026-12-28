#include "morepictures.h"

#include "wallpapers.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace
{
QString indexPath()
{
    const QString env = qEnvironmentVariable("ZIRAH_WALLPAPER_INDEX");   // tests, from a build folder
    if (!env.isEmpty() && !QCoreApplication::applicationDirPath().startsWith(QLatin1String("/usr/"))) return env;
    return QStringLiteral("/usr/share/zirah/wallpapers/index.json");
}

QString fetchProgram()
{
    const QString env = qEnvironmentVariable("ZIRAH_WALLPAPER_FETCH");
    const QString dir = QCoreApplication::applicationDirPath();
    if (!dir.startsWith(QLatin1String("/usr/"))) {
        if (!env.isEmpty()) return env;
        const QString beside = dir + QStringLiteral("/zirah-wallpaper-fetch");
        if (QFileInfo::exists(beside)) return beside;
    }
    return QStringLiteral("/usr/libexec/zirah-wallpaper-fetch");
}

// The shelf's names: "dusk.webp", "unix-great-wave.webp", "great-wave-whole.webp"
bool goodName(const QString &name)
{
    static const QRegularExpression re(QStringLiteral("^[a-z0-9][a-z0-9-]{0,60}\\.webp$"));
    return re.match(name).hasMatch();
}
}   // namespace

MorePictures::MorePictures(QObject *parent) : QObject(parent)
{
    m_throttle.setSingleShot(true);
    m_throttle.setInterval(120);
    connect(&m_throttle, &QTimer::timeout, this, [this] {
        if (m_dirty) {
            m_dirty = false;
            emit changed();
        }
    });
    QFile f(indexPath());
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonObject index = QJsonDocument::fromJson(f.read(512 * 1024)).object();
    static const QRegularExpression id(QStringLiteral("^[a-z][a-z0-9-]{1,40}$"));
    for (const QJsonValue &v : index.value(QLatin1String("more")).toArray()) {
        const QJsonObject o = v.toObject();
        Picture p;
        p.id = o.value(QLatin1String("id")).toString();
        p.group = o.value(QLatin1String("group")).toString();
        if (!id.match(p.id).hasMatch()) continue;
        bool ok = true;
        for (const QJsonValue &fv : o.value(QLatin1String("files")).toArray()) {
            const QJsonObject fo = fv.toObject();
            File file{fo.value(QLatin1String("name")).toString(), qint64(fo.value(QLatin1String("bytes")).toDouble()),
                      fo.value(QLatin1String("sha256")).toString().toLatin1().toLower()};
            ok = ok && goodName(file.name) && file.bytes > 0 && file.bytes <= 24 * 1024 * 1024 && file.sha256.size() == 64;
            p.files << file;
            p.bytes += file.bytes;
        }
        if (!ok || p.files.isEmpty()) continue;
        QJsonObject words = o;
        words.remove(QLatin1String("files"));
        p.words = words.toVariantMap();
        m_pictures << p;
    }
}

MorePictures::~MorePictures() { stop(); }

QString MorePictures::folder() const { return zirah::wallpapers::shelfDir(); }

const MorePictures::Picture *MorePictures::find(const QString &id) const
{
    for (const Picture &p : m_pictures)
        if (p.id == id) return &p;
    return nullptr;
}

bool MorePictures::have(const Picture &p) const
{
    for (const File &f : p.files) {
        const QFileInfo fi(folder() + u'/' + f.name);
        if (!fi.isFile() || fi.size() != f.bytes) return false;
    }
    return true;
}

QVariantList MorePictures::pictures() const
{
    QVariantList out;
    for (const Picture &p : m_pictures) {
        QVariantMap m = p.words;
        const bool got = have(p);
        const int at = m_queue.indexOf(p.id);
        m.insert("bytes", double(p.bytes));
        m.insert("have", got);
        m.insert("state", at == 0 ? QStringLiteral("getting") : at > 0 ? QStringLiteral("waiting")
                         : m_errors.contains(p.id) ? QStringLiteral("failed") : QString());
        m.insert("done", at == 0 ? double(m_doneBefore + m_doneNow) : 0.0);
        m.insert("error", m_errors.value(p.id));
        if (got) m.insert("dir", folder());
        out << m;
    }
    return out;
}

void MorePictures::get(const QString &id)
{
    const Picture *p = find(id);
    if (!p || m_queue.contains(id)) return;
    m_errors.remove(id);
    if (have(*p)) {
        emit changed();
        emit got(id);
        return;
    }
    m_queue << id;
    emit changed();
    if (m_queue.size() == 1) next();
}

void MorePictures::cancel(const QString &id)
{
    const int at = m_queue.indexOf(id);
    if (at < 0) return;
    if (at == 0) stop();
    m_queue.removeAt(at);
    emit changed();
    if (at == 0) next();
}

bool MorePictures::remove(const QString &id)
{
    const Picture *p = find(id);
    if (!p || m_queue.contains(id)) return false;
    bool all = true;
    for (const File &f : p->files) {
        const QString path = folder() + u'/' + f.name;
        if (QFileInfo::exists(path) && !QFile::remove(path)) all = false;
    }
    m_errors.remove(id);
    emit changed();
    return all;
}

QString MorePictures::path(const QString &id, const QString &style) const
{
    const Picture *p = find(id);
    if (!p || !have(*p)) return {};
    const QString name = (style.isEmpty() ? QString() : style + u'-') + id + QStringLiteral(".webp");
    for (const File &f : p->files)
        if (f.name == name) return folder() + u'/' + name;
    return {};
}

QString MorePictures::idOf(const QString &path) const
{
    if (!path.startsWith(folder() + u'/')) return {};
    QString name = QFileInfo(path).completeBaseName();
    for (const char *style : {"unix-", "gray-", "mono-"})
        if (name.startsWith(QLatin1String(style))) name = name.mid(5);
    return find(name) ? name : QString();
}

void MorePictures::next()
{
    while (!m_queue.isEmpty()) {
        const Picture *p = find(m_queue.first());
        if (!p) {
            m_queue.removeFirst();
            continue;
        }
        // The first of its files not here yet
        m_doneBefore = 0;
        const File *want = nullptr;
        for (const File &f : p->files) {
            const QFileInfo fi(folder() + u'/' + f.name);
            if (fi.isFile() && fi.size() == f.bytes) m_doneBefore += f.bytes;
            else if (!want) want = &f;
        }
        if (!want) {
            const QString id = p->id;
            m_queue.removeFirst();
            emit changed();
            emit got(id);
            continue;
        }
        m_file = *want;
        m_doneNow = 0;
        m_stderr.clear();
        m_hash.reset();
        QDir().mkpath(folder());
        m_part = std::make_unique<QFile>(folder() + QStringLiteral("/.") + m_file.name + QStringLiteral(".part"));
        if (!m_part->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            fail(p->id, tr("The picture couldn’t be saved in your wallpapers folder."));
            return;
        }
        m_proc = new QProcess(this);
        m_proc->setProgram(fetchProgram());
        m_proc->setArguments({m_file.name});
        m_proc->setProcessChannelMode(QProcess::SeparateChannels);
        QProcess *proc = m_proc;
        connect(proc, &QProcess::readyReadStandardOutput, this, [this, proc] {
            if (proc != m_proc) return;
            const QByteArray part = proc->readAllStandardOutput();
            if (m_doneNow + part.size() > m_file.bytes) {
                fail(m_queue.first(), tr("What came from zirah.org wasn’t the picture Zirah expects, so it wasn’t kept."));
                return;
            }
            if (m_part->write(part) != part.size()) {
                fail(m_queue.first(), tr("The picture couldn’t be saved in your wallpapers folder."));
                return;
            }
            m_hash.addData(part);
            m_doneNow += part.size();
            notify();
        });
        connect(proc, &QProcess::readyReadStandardError, this, [this, proc] {
            if (proc != m_proc) return;
            m_stderr += QString::fromUtf8(proc->readAllStandardError());
            m_stderr = m_stderr.left(2000);
        });
        connect(proc, &QProcess::finished, this, [this, proc](int code, QProcess::ExitStatus status) {
            if (proc != m_proc) return;
            finishFile(status == QProcess::NormalExit ? code : -1);
        });
        connect(proc, &QProcess::errorOccurred, this, [this, proc](QProcess::ProcessError e) {
            if (proc != m_proc || e != QProcess::FailedToStart) return;
            fail(m_queue.first(), tr("The part of Zirah that fetches pictures isn’t installed."));
        });
        proc->start();
        emit changed();
        return;
    }
}

void MorePictures::finishFile(int exitCode)
{
    if (m_queue.isEmpty()) return;
    const QString id = m_queue.first();
    const QByteArray rest = m_proc->readAllStandardOutput();
    if (m_doneNow + rest.size() > m_file.bytes || m_part->write(rest) != rest.size()) {
        fail(id, tr("What came from zirah.org wasn’t the picture Zirah expects, so it wasn’t kept."));
        return;
    }
    m_hash.addData(rest);
    m_doneNow += rest.size();
    if (exitCode != 0) {
        const QString why = m_stderr.section(u'\n', 0, 0).trimmed();
        if (why.startsWith(QLatin1String("offline")))
            fail(id, tr("Zirah couldn’t reach zirah.org. Check that you’re online, then try again."));
        else
            fail(id, tr("zirah.org didn’t send the picture (%1). Try again later.")
                         .arg(why.startsWith(QLatin1String("failed: ")) ? why.mid(8) : why.isEmpty() ? tr("it stopped") : why));
        return;
    }
    if (m_doneNow != m_file.bytes || m_hash.result().toHex() != m_file.sha256) {
        fail(id, tr("What came from zirah.org wasn’t the picture Zirah expects, so it wasn’t kept."));
        return;
    }
    m_part->close();
    const QString target = folder() + u'/' + m_file.name;
    QFile::remove(target);
    if (!m_part->rename(target)) {
        fail(id, tr("The picture couldn’t be saved in your wallpapers folder."));
        return;
    }
    QFile::setPermissions(target, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther);
    m_part.reset();
    m_proc->deleteLater();
    m_proc = nullptr;
    next();
}

void MorePictures::fail(const QString &id, const QString &why)
{
    const bool current = !m_queue.isEmpty() && m_queue.first() == id;
    if (current) stop();
    m_queue.removeAll(id);
    m_errors.insert(id, why);
    emit changed();
    emit failed(id, why);
    if (current) next();
}

void MorePictures::stop()
{
    if (m_proc) {
        QProcess *proc = m_proc;
        m_proc = nullptr;
        proc->disconnect(this);
        proc->kill();
        proc->waitForFinished(1000);
        proc->deleteLater();
    }
    if (m_part) {
        m_part->close();
        m_part->remove();
        m_part.reset();
    }
    m_doneNow = 0;
}

void MorePictures::notify()
{
    m_dirty = true;
    if (!m_throttle.isActive()) m_throttle.start();
}
