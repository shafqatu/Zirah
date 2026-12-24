#pragma once
// zirah-widget-walled once Qt runs: what a widget may reach (the URL
// interceptor and the network), the windows it may show, the host's lines on
// stdin, its own on stdout, and Control Panel's previews
// (src/widgets/CONTRACT.md, "Host ↔ walled widget").
#include <QFileSystemWatcher>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QQmlAbstractUrlInterceptor>
#include <QQmlNetworkAccessManagerFactory>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>

class QQmlEngine;
class QQuickItem;
class QQuickWindow;
class QSocketNotifier;
class QWindow;
namespace zirah::widgetnet { class Link; }

namespace walled
{
// What a widget agreed to, and its folder: set once, before any QML runs
struct Agreed
{
    QString dir;            // the widget's folder, absolute, no trailing /
    QStringList online;     // host names, lower case
    QString qtQml;          // Qt's own QML modules
};
void setAgreed(const Agreed &agreed);
bool hostAgreed(const QUrl &url);

// file: only inside the widget's folder (and never a qmldir there: no
// plugins), Qt's own modules, Zirah's resources; https: only to agreed hosts;
// anything else becomes a URL that doesn't load
class Interceptor : public QQmlAbstractUrlInterceptor
{
public:
    QUrl intercept(const QUrl &url, DataType type) override;
};

// GET, HEAD and POST to agreed hosts over https, with the widget's own
// headers only (never Authorization, Cookie and the rest Zirah keeps:
// src/widgets/net/rules.h), redirects only to agreed hosts, no proxy, no disk
// cache; everything else fails. A widget with a courier has no network of
// its own: every request becomes a CourierReply instead
class WalledNetwork : public QNetworkAccessManager
{
public:
    WalledNetwork(bool viaCourier, QObject *parent);
protected:
    QNetworkReply *createRequest(Operation op, const QNetworkRequest &request, QIODevice *data) override;
private:
    bool m_viaCourier;
};

class NetworkFactory : public QQmlNetworkAccessManagerFactory
{
public:
    bool viaCourier = false;
    QNetworkAccessManager *create(QObject *parent) override { return new WalledNetwork(viaCourier, parent); }
};

// The socket to the widget's courier (descriptor 3; src/widgets/CONTRACT.md,
// "Widget ↔ courier"), in the main thread. Requests come from any thread
// (pictures load in a thread of their own); answers go back by signal
class CourierLink : public QObject
{
    Q_OBJECT
public:
    explicit CourierLink(int fd, QObject *parent = nullptr);
    static CourierLink *instance();
    static quint64 nextId();
    // From any thread
    void post(quint64 id, const QJsonObject &head, const QByteArray &body);
    void cancel(quint64 id);
signals:
    void answered(quint64 id, const QJsonObject &head, const QByteArray &body);
    void gone();
private:
    zirah::widgetnet::Link *m_link = nullptr;
};

// A request through the courier, as a QNetworkReply (what Fetch's
// XMLHttpRequest, Image and Loader read)
class CourierReply : public QNetworkReply
{
    Q_OBJECT
public:
    CourierReply(QNetworkAccessManager::Operation op, const QNetworkRequest &request, const QByteArray &method, const QByteArray &body,
                 QObject *parent);
    void abort() override;
    bool isSequential() const override { return true; }
    qint64 bytesAvailable() const override { return m_data.size() - m_pos + QIODevice::bytesAvailable(); }
protected:
    qint64 readData(char *data, qint64 max) override;
private:
    void answered(quint64 id, const QJsonObject &head, const QByteArray &body);
    void failWith(NetworkError code, const QString &why);
    quint64 m_id = 0;
    QByteArray m_data;
    qint64 m_pos = 0;
    bool m_done = false;
};

// "A Window a widget makes is closed": any window but ours that shows is hidden again
class WindowGuard : public QObject
{
public:
    QSet<QWindow *> ours;
    bool eventFilter(QObject *watched, QEvent *event) override;
};

// Zirah.Ui's Theme and the layout direction from a "look" (the host's line,
// or one of the previews' seven): name, level, accent, night, uiFont,
// monoFont, textScale, rtl
void applyLook(QQmlEngine &engine, const QVariantMap &look);

// One JSON line on stdout (dropped past 8 KB); false once the host is gone
bool say(const QJsonObject &line);

// The host's lines on stdin: feed, look, row, tile, key; quits when stdin ends
class HostLines : public QObject
{
    Q_OBJECT
public:
    HostLines(QQmlEngine &engine, QObject *parent = nullptr);
    // Before the widget shows: wait up to ms for the first look line
    void waitForLook(int ms);
    void start();
signals:
    void ended();
private:
    void readSome();
    void handle(const QByteArray &line);
    QQmlEngine &m_engine;
    QByteArray m_buffer;
    QSocketNotifier *m_notifier = nullptr;
    bool m_sawLook = false;
};

// A person's widget on the desktop: the window, what its BarItem and
// QuickTile show, where it was moved, "Remove"
class Shown : public QObject
{
    Q_OBJECT
public:
    explicit Shown(QObject *parent = nullptr) : QObject(parent) {}
public slots:
    void moved(const QString &screen, int x, int y);
    void removeAsked();
    void item(const QVariantMap &item);
    void itemGone();
    void tile(const QVariantMap &tile);
    void tileGone();
    // The kit's "Add key…" (WidgetFeed.askKey())
    void askKey();
};

// Control Panel's live pictures: the widget in DIR drawn seven times
class Preview : public QObject
{
    Q_OBJECT
public:
    Preview(QQmlEngine &engine, QQuickWindow &view, const QString &dir, const QString &out, QObject *parent = nullptr);
    void start();
private:
    void reload();
    void draw();
    void watch();
    QQmlEngine &m_engine;
    QQuickWindow &m_view;
    QString m_dir, m_out;
    QPointer<QQuickItem> m_item;
    QFileSystemWatcher m_watcher;
    QTimer m_every, m_soon;
    int m_drawn = 0;
    bool m_failed = false;
};

// Data a preview shows for battery, computer, weather and calendar
void sampleFeed();
// Not loading a widget whose folder has a qmldir anywhere (it could name a plugin)
QString folderProblem(const QString &dir);
}
