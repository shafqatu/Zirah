#include "speech.h"

#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>

namespace dict
{

namespace
{
QString cleanWord(const QString &word)
{
    // Words only: no eSpeak markup, no control characters, short
    QString w = word.left(80);
    w.remove(QRegularExpression(QStringLiteral("[\\x00-\\x1f<>\\[\\]]")));
    return w.simplified();
}

bool validVoice(const QString &v)
{
    static const QRegularExpression ok(QStringLiteral("^[a-z]{2,3}(-[a-z0-9]{2,8})?$"));
    return ok.match(v).hasMatch();
}
}   // namespace

QString Speech::program()
{
    const QString env = qEnvironmentVariable("ZIRAH_ESPEAK");
    for (const QString &p : {env, QStringLiteral("/usr/bin/espeak-ng")})
        if (!p.isEmpty() && QFileInfo(p).isExecutable()) return p;
    return QString();
}

QString Speech::ipa(const QString &word, const QString &voice)
{
    const QString prog = program();
    const QString w = cleanWord(word);
    if (prog.isEmpty() || w.isEmpty() || !validVoice(voice)) return QString();
    QProcess p;
    p.start(prog, {QStringLiteral("-q"), QStringLiteral("--ipa"), QStringLiteral("-v"), voice, QStringLiteral("--stdin")});
    if (!p.waitForStarted(2000)) return QString();
    p.write(w.toUtf8() + '\n');
    p.closeWriteChannel();
    if (!p.waitForFinished(3000)) {
        p.kill();
        p.waitForFinished(500);
        return QString();
    }
    const QString out = QString::fromUtf8(p.readAllStandardOutput()).simplified();
    return out.isEmpty() ? QString() : u'/' + out + u'/';
}

bool Speech::say(const QString &word, const QString &voice)
{
    const QString prog = program();
    const QString w = cleanWord(word);
    if (prog.isEmpty() || w.isEmpty() || !validVoice(voice)) return false;
    QProcess p;
    p.start(prog, {QStringLiteral("-v"), voice, QStringLiteral("-s"), QStringLiteral("150"), QStringLiteral("--stdin")});
    if (!p.waitForStarted(2000)) return false;
    p.write(w.toUtf8() + '\n');
    p.closeWriteChannel();
    if (!p.waitForFinished(10000)) {
        p.kill();
        return false;
    }
    return p.exitCode() == 0;
}

}   // namespace dict
