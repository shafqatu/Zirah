// SPDX-License-Identifier: GPL-3.0-or-later
#include "calculator.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace aicalc {
namespace {
constexpr int kCallMs = 15 * 1000;   // the Calculator stops a sum at 10 s; then it says so
constexpr qsizetype kReplyMost = 1024 * 1024;

QString tidy(QString s)
{
    s.replace(QRegularExpression(QStringLiteral("[\\x00-\\x1f\\x7f]+")), QStringLiteral(" "));
    return s.simplified().left(kSumChars);
}
} // namespace

QJsonObject tool()
{
    return QJsonObject{
        {"type", "function"},
        {"function",
         QJsonObject{
             {"name", "calculate"},
             {"description",
              "Work sums out exactly with Zirah's Calculator. Use it for every number you'd otherwise work out yourself: "
              "arithmetic, percentages (\"17.5% of 1284.40\"), units (\"5 ft 11 in to cm\"), dates, averages. Each "
              "expression is one line; a line like \"price = 1284.40\" can be used by the lines after it."},
             {"parameters",
              QJsonObject{{"type", "object"},
                          {"properties",
                           QJsonObject{{"expressions", QJsonObject{{"type", "array"},
                                                                   {"items", QJsonObject{{"type", "string"}}},
                                                                   {"description", "The sums, e.g. [\"1284.40 * 17.5%\", \"1284.40 + 224.77\"]"}}}}},
                          {"required", QJsonArray{"expressions"}}}},
         }},
    };
}

QStringList sumsOf(const QString &arguments)
{
    QStringList out;
    auto add = [&out](const QJsonValue &v) {
        if (out.size() >= kSumsMost) return;
        if (v.isDouble()) out << QString::number(v.toDouble(), 'g', 17);
        if (!v.isString()) return;
        // One string with several lines: each a sum
        for (const QString &line : v.toString().split(u'\n')) {
            const QString s = tidy(line);
            if (!s.isEmpty() && out.size() < kSumsMost) out << s;
        }
    };
    const QJsonDocument doc = QJsonDocument::fromJson(arguments.toUtf8());
    if (doc.isObject()) {
        const QJsonObject o = doc.object();
        for (const char *key : {"expressions", "expression", "sums", "sum", "input", "query"}) {
            const QJsonValue v = o.value(QLatin1String(key));
            if (v.isArray())
                for (const QJsonValue &e : v.toArray()) add(e);
            else add(v);
            if (!out.isEmpty()) break;
        }
    } else if (doc.isArray()) {
        for (const QJsonValue &e : doc.array()) add(e);
    } else if (!arguments.trimmed().isEmpty() && !arguments.contains(u'{')) {
        add(QJsonValue(arguments));
    }
    return out;
}

QString toolMessage(const QJsonArray &lines)
{
    QStringList out;
    for (const QJsonValue &v : lines) {
        const QJsonObject l = v.toObject();
        const QString sum = l.value(QLatin1String("sum")).toString();
        if (l.contains(QLatin1String("error"))) out << QStringLiteral("%1: the Calculator couldn't work this out (%2)").arg(sum, l.value(QLatin1String("error")).toString());
        else out << QStringLiteral("%1 = %2").arg(sum, l.value(QLatin1String("answer")).toString());
    }
    return out.join(u'\n');
}

Client::Client(const QString &socketPath, QObject *parent) : QObject(parent), m_path(socketPath)
{
    m_watch.setSingleShot(true);
    connect(&m_watch, &QTimer::timeout, this, [this] { end({}, QStringLiteral("The Calculator didn't answer in time.")); });
}

Client::~Client() { cancel(); }

void Client::calculate(const QStringList &sums, const Then &then)
{
    if (m_sock) {
        then({}, QStringLiteral("The Calculator is busy."));
        return;
    }
    m_sums = sums.mid(0, kSumsMost);
    m_then = then;
    m_in.clear();
    m_watch.start(kCallMs);
    m_sock = new QLocalSocket(this);
    auto line = [](const QJsonObject &o) { return QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n'; };
    const QByteArray hello =
        line({{"jsonrpc", "2.0"}, {"id", 1}, {"method", "initialize"},
              {"params", QJsonObject{{"protocolVersion", "2025-11-25"}, {"capabilities", QJsonObject{}},
                                     {"clientInfo", QJsonObject{{"name", "zirah-aid"}, {"version", "0.9.8"}}}}}})
        + line({{"jsonrpc", "2.0"}, {"method", "notifications/initialized"}})
        + line({{"jsonrpc", "2.0"}, {"id", 2}, {"method", "tools/call"},
                {"params", QJsonObject{{"name", "calculate"}, {"arguments", QJsonObject{{"expressions", QJsonArray::fromStringList(m_sums)}}}}}});
    connect(m_sock, &QLocalSocket::connected, this, [this, hello] {
        if (m_sock) m_sock->write(hello);
    });
    connect(m_sock, &QLocalSocket::readyRead, this, &Client::onRead);
    connect(m_sock, &QLocalSocket::errorOccurred, this, [this](QLocalSocket::LocalSocketError) {
        end({}, QStringLiteral("The Calculator isn't there."));
    });
    connect(m_sock, &QLocalSocket::disconnected, this, [this] { end({}, QStringLiteral("The Calculator stopped.")); });
    m_sock->connectToServer(m_path);
}

void Client::cancel()
{
    m_then = nullptr;
    m_watch.stop();
    if (!m_sock) return;
    QLocalSocket *s = m_sock;
    m_sock = nullptr;
    s->disconnect(this);
    s->abort();
    s->deleteLater();
}

void Client::onRead()
{
    if (!m_sock) return;
    m_in += m_sock->readAll();
    if (m_in.size() > kReplyMost) return end({}, QStringLiteral("The Calculator's answer was too long."));
    for (qsizetype nl; (nl = m_in.indexOf('\n')) >= 0;) {
        const QJsonObject m = QJsonDocument::fromJson(m_in.left(nl)).object();
        m_in.remove(0, nl + 1);
        if (m.value(QLatin1String("id")).toInt() != 2) continue;
        if (m.contains(QLatin1String("error")))
            return end({}, m.value(QLatin1String("error")).toObject().value(QLatin1String("message")).toString().left(200));
        const QJsonObject result = m.value(QLatin1String("result")).toObject();
        QJsonArray lines;
        for (const QJsonValue &v : result.value(QLatin1String("structuredContent")).toObject().value(QLatin1String("lines")).toArray()) {
            const QJsonObject l = v.toObject();
            QJsonObject one{{"sum", tidy(l.value(QLatin1String("input")).toString())}};
            if (l.contains(QLatin1String("error"))) one.insert(QStringLiteral("error"), tidy(l.value(QLatin1String("error")).toString()));
            else one.insert(QStringLiteral("answer"), tidy(l.value(QLatin1String("answer")).toString()));
            if (const QString note = tidy(l.value(QLatin1String("note")).toString()); !note.isEmpty()) one.insert(QStringLiteral("note"), note);
            lines.append(one);
        }
        // A Calculator without the structured answer: its text, "sum  →  answer" a line
        if (lines.isEmpty())
            for (const QJsonValue &c : result.value(QLatin1String("content")).toArray()) {
                for (const QString &t : c.toObject().value(QLatin1String("text")).toString().split(u'\n')) {
                    const qsizetype at = t.indexOf(QStringLiteral("  →  "));
                    if (at > 0) lines.append(QJsonObject{{"sum", tidy(t.left(at))}, {"answer", tidy(t.mid(at + 5))}});
                }
            }
        if (lines.isEmpty()) return end({}, QStringLiteral("The Calculator gave no answer."));
        return end(lines, {});
    }
}

void Client::end(const QJsonArray &lines, const QString &why)
{
    Then then = std::move(m_then);
    m_then = nullptr;
    m_watch.stop();
    if (m_sock) {
        QLocalSocket *s = m_sock;
        m_sock = nullptr;
        s->disconnect(this);
        s->abort();
        s->deleteLater();
    }
    if (then) then(lines, why);
}

} // namespace aicalc
