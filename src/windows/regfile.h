// A Windows drive's registry files (user.reg, system.reg), changed as text
// while nothing of that drive runs. Their format, as the runtime writes them:
//
//   WINE REGISTRY Version 2
//   [Software\\Wine\\Drivers] 1733900000
//   #time=1db4b7e0e2c3f00
//   "Graphics"="wayland"
//   "ShowCrashDialog"=dword:00000000
//
// Keys and value names are matched without regard to case, as Windows does.
#pragma once

#include <QDateTime>
#include <QFile>
#include <QSaveFile>
#include <QString>
#include <QStringList>

namespace zirahwindows
{
class RegFile
{
public:
    bool load(const QString &path)
    {
        m_path = path;
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) return false;
        m_lines = QString::fromUtf8(f.readAll()).split(u'\n');
        return true;
    }

    bool save() const
    {
        QSaveFile f(m_path);
        if (!f.open(QIODevice::WriteOnly)) return false;
        f.write(m_lines.join(u'\n').toUtf8());
        return f.commit();
    }

    static QString str(const QString &s) { return u'"' + escape(s) + u'"'; }
    static QString expandStr(const QString &s) { return QStringLiteral("str(2):") + str(s); }
    static QString dword(quint32 v) { return QStringLiteral("dword:%1").arg(v, 8, 16, QLatin1Char('0')); }

    // name "" = the key's default value (@)
    void set(const QString &key, const QString &name, const QString &literal)
    {
        const QString line = (name.isEmpty() ? QStringLiteral("@") : str(name)) + u'=' + literal;
        int at = section(key);
        if (at < 0) {
            if (!m_lines.isEmpty() && m_lines.last().isEmpty()) m_lines.removeLast();
            m_lines << QString() << QStringLiteral("[%1] %2").arg(escape(key)).arg(QDateTime::currentSecsSinceEpoch()) << line << QString();
            return;
        }
        const int end = sectionEnd(at);
        for (int i = at + 1; i < end; ++i)
            if (isValue(m_lines[i], name)) {
                m_lines[i] = line;
                return;
            }
        int insert = at + 1;
        while (insert < end && m_lines[insert].startsWith(u'#')) ++insert;
        m_lines.insert(insert, line);
    }

    void remove(const QString &key, const QString &name)
    {
        const int at = section(key);
        if (at < 0) return;
        const int end = sectionEnd(at);
        for (int i = at + 1; i < end; ++i)
            if (isValue(m_lines[i], name)) {
                m_lines.removeAt(i);
                return;
            }
    }

    // The value's literal as written ("\"wayland\"", "dword:00000000"), or a null string
    QString value(const QString &key, const QString &name) const
    {
        const int at = section(key);
        if (at < 0) return {};
        const int end = sectionEnd(at);
        for (int i = at + 1; i < end; ++i)
            if (isValue(m_lines[i], name)) return m_lines[i].mid(m_lines[i].indexOf(u"\"=") + 2);
        return {};
    }

private:
    static QString escape(const QString &s)
    {
        QString out;
        out.reserve(s.size() + 8);
        for (const QChar c : s) {
            if (c == u'\\' || c == u'"') out += u'\\';
            out += c;
        }
        return out;
    }

    int section(const QString &key) const
    {
        const QString head = u'[' + escape(key) + u']';
        for (int i = 0; i < m_lines.size(); ++i)
            if (m_lines[i].startsWith(u'[') && m_lines[i].startsWith(head, Qt::CaseInsensitive)) return i;
        return -1;
    }

    int sectionEnd(int at) const
    {
        int i = at + 1;
        while (i < m_lines.size() && !m_lines[i].startsWith(u'[')) ++i;
        // Before the blank lines that end it
        while (i - 1 > at && m_lines[i - 1].trimmed().isEmpty()) --i;
        return i;
    }

    static bool isValue(const QString &line, const QString &name)
    {
        if (name.isEmpty()) return line.startsWith(QLatin1String("@="));
        const QString head = str(name) + u'=';
        return line.startsWith(head, Qt::CaseInsensitive);
    }

    QString m_path;
    QStringList m_lines;
};
}
