// A widget's keys in Zirah's keyring (src/widgets/CONTRACT.md, "Where a key
// is kept"): over the keyring's control socket (src/keyring/control.h; never
// the session bus), one item per widget and site, under the schema
// "zirah-widget-key": outside org.zirah.*, so only the program that saved
// them, this host, reads them without the keyring asking. One request at a
// time, on a thread of its own (the keyring may ask the person first);
// answers come back on the main thread. Nothing here logs or keeps a key.
#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QThreadPool>

#include <atomic>
#include <functional>

namespace zirah::widgets {

class KeyBox : public QObject {
    Q_OBJECT
public:
    explicit KeyBox(QObject *parent = nullptr);
    ~KeyBox() override;

    // code: 0 found (key is it), 4 none kept, anything else: the keyring
    // couldn't say (not running, locked and the person said no)
    using Got = std::function<void(int code, QByteArray key)>;
    using Done = std::function<void(bool ok)>;
    // `id`: the widget's key id (Store::keyIds), in each item's attributes
    void get(const QString &widget, const QString &id, const QString &host, Got done);
    void put(const QString &widget, const QString &id, const QString &host, const QString &label, const QByteArray &key, Done done);
    // host "": every key of the widget
    // host "": every site's
    void remove(const QString &widget, const QString &id, const QString &host, Done done = {});

    static QString socketPath();
    static QByteArray attributes(const QString &widget, const QString &id, const QString &host);

private:
    QThreadPool m_pool;
    std::atomic<bool> m_quitting{false};
};

void wipe(QByteArray &b);

} // namespace zirah::widgets
