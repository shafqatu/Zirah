#pragma once
// Ask Professor's sums (0.9.8, "AI tools can use the Calculator"): the
// model asks for them with its "calculate" tool, and zirah-aid has them
// worked out by the Calculator itself, walled off in a service of its own
// (zirah-ai-calculator@.service: no network, no files, a user of its own),
// through its MCP door on /run/zirah-ai-calculator.sock. One connection a
// call; it ends with it.
#include <QJsonArray>
#include <QLocalSocket>
#include <QObject>
#include <QStringList>
#include <QTimer>

#include <functional>

namespace aicalc {

constexpr int kSumsMost = 12;       // in one call
constexpr int kSumChars = 300;

// The tool the model is offered (OpenAI style, for llama-server --jinja)
QJsonObject tool();

// The sums the model asked for: its tool call's arguments as it wrote them
// ({"expressions": [...]}, or a few other ways small models write them);
// at most kSumsMost, each cut to kSumChars. Empty: none it could read.
QStringList sumsOf(const QString &arguments);

// What goes back to the model for one call: "sum = answer" lines
QString toolMessage(const QJsonArray &lines);

class Client : public QObject
{
    Q_OBJECT
public:
    explicit Client(const QString &socketPath, QObject *parent = nullptr);
    ~Client() override;
    // [{sum, answer} or {sum, error}], in order; why when the Calculator
    // couldn't be reached or didn't answer in time (then lines is empty)
    using Then = std::function<void(const QJsonArray &lines, const QString &why)>;
    void calculate(const QStringList &sums, const Then &then);
    void cancel();
    bool busy() const { return m_sock != nullptr; }

private:
    void onRead();
    void end(const QJsonArray &lines, const QString &why);

    QString m_path;
    QLocalSocket *m_sock = nullptr;
    QByteArray m_in;
    QStringList m_sums;
    Then m_then;
    QTimer m_watch;
};

} // namespace aicalc
