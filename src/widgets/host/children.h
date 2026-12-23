// What the host runs walled off (src/widgets/CONTRACT.md): a person's widget
// in zirah-widget-walled, one per placement, and the bar scripts. Both speak
// only in JSON lines; what they say goes to the shell as data, after the host
// stamps who said it.
#pragma once

#include <QDateTime>
#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>

#include <rules.h>

class QFileSystemWatcher;

namespace zirah::widgets {

// The walled program (ZIRAH_WIDGET_WALLED in a build with -DZIRAH_WIDGETS_DEV_PROGRAMS)
QString walledProgram();
// A widget's courier, for its keys (ZIRAH_WIDGET_NET in a build with -DZIRAH_WIDGETS_DEV_PROGRAMS)
QString courierProgram();
// A courier and its widget: socketpair(), the walled end and the courier's
// end at descriptor 3 in each (every other descriptor above 2 closed at exec)
void startWithSocket(QProcess *p, int fd);
// The environment a walled child gets: the session's, without what could
// change how it loads (LD_*, Qt's plugin and import paths)
QProcessEnvironment childEnvironment();

// A child's lines: at most 8 KB each, at most 20 a second; the rest is dropped
class LineReader {
public:
    QList<QByteArray> take(const QByteArray &more);
private:
    QByteArray m_buffer;
    QElapsedTimer m_second;
    int m_count = 0;
};

class WalledWidget : public QObject {
    Q_OBJECT
public:
    struct Setup {
        QString placement, widget, title, dir, screen;
        int x = 0, y = 0;
        QStringList reads, online;   // what was agreed (own: what its file says)
        QList<zirah::widgetnet::KeySpec> keys;   // the keys it may use (0.9.7): then it has a courier
    };
    explicit WalledWidget(const Setup &s, QObject *parent = nullptr);
    ~WalledWidget() override;

    const Setup &setup() const { return m_setup; }
    void send(const QVariantMap &line);
    // Only the agreed part of what Zirah knows
    void feed(const QVariantMap &all);
    void look(const QVariantMap &look);
    void row(const QString &row) { send({{QStringLiteral("t"), QStringLiteral("row")}, {QStringLiteral("row"), row}}); }
    void tile() { send({{QStringLiteral("t"), QStringLiteral("tile")}}); }
    // Its keys, for its courier (key "" while there's none), and what its
    // kit face shows: state "" (all there), "missing" or "refused", for host
    void setKeys(const QList<QPair<zirah::widgetnet::KeySpec, QByteArray>> &keys);
    void keyState(const QString &state, const QString &host);
    bool hasKeys() const { return !m_setup.keys.isEmpty(); }

signals:
    // An item or tile line for the shell, already stamped with the widget's id and title
    void toShell(const QVariantMap &line);
    void moved(const QString &placement, const QString &screen, int x, int y);
    void removeAsked(const QString &placement);
    // From its courier: a request went with the key (the site's status); the
    // key is missing or the site refused it. From the widget: "Add key…"
    void keyUsed(const QString &widget, const QString &host, int status);
    void keyNeeded(const QString &widget, const QString &host, const QString &why);
    void keyAsked(const QString &widget);

private:
    void launch();
    void ended();
    void take(const QByteArray &line);
    void fromCourier(const QByteArray &line);
    void sendKeys();

    Setup m_setup;
    QPointer<QProcess> m_process;
    QPointer<QProcess> m_courier;
    LineReader m_lines, m_courierLines;
    QByteArray m_keysLine;        // the courier's "keys" line (the keys in it): kept for a restart, wiped after
    QVariantMap m_lastKey;        // the face's "key" line
    QTimer m_restart;
    QList<qint64> m_ends;
    QVariantMap m_lastFeed, m_lastLook;
    bool m_hadItem = false, m_hadTile = false;
    bool m_quitting = false;
};

// The bar scripts: every executable file in bar-scripts/, run every N seconds
// through `zirah-widget-walled --script`, while the switch is on
class BarScripts : public QObject {
    Q_OBJECT
public:
    explicit BarScripts(QObject *parent = nullptr);
    void setOn(bool on);
    bool isOn() const { return m_on; }
    // A row of a script's menu was clicked (id "script/FILE")
    void pick(const QString &id, const QString &row);
    QStringList files() const;

    // What a script printed, as the shell's item line ({} if it printed nothing)
    static QVariantMap itemFrom(const QString &file, const QByteArray &output);
    // name.5s.sh → 5; otherwise 10; at least 2
    static int everyOf(const QString &file);

signals:
    void toShell(const QVariantMap &line);

private:
    struct Script {
        QTimer *timer = nullptr;
        QPointer<QProcess> process;
        QString pending;   // a row to run with next
        bool shown = false;
    };
    void rescan();
    void run(const QString &file, const QString &row = {});
    void drop(const QString &file);

    bool m_on = false;
    QFileSystemWatcher *m_watch = nullptr;
    QHash<QString, Script> m_scripts;
};

} // namespace zirah::widgets
