#pragma once
// Phone scanning, for QML. Zirah Reader shows a code; the phone's own browser
// opens a page from this computer (served by zirah-reader-scanhelper, only on a
// network the person trusts) and sends photos of pages. Each page is locked
// on the phone with a key that's only in the code, after the # of its
// address, which browsers never send: the helper and the network only ever
// see locked pages. This side makes the key (32 random bytes, kept in memory
// only while the code shows), draws the code, and opens each page as it comes
// (libsodium's crypto_secretbox_open_easy) into a private file.
//
//   PhoneLink {
//       id: phone
//       onPageArrived: (path, n) => scan.addPhoto(path)
//   }
//   Image { source: phone.qrSource; smooth: false }   // state "open"
//
// The "phoneqr" image provider is added to the engine by the first PhoneLink.
#include <QObject>
#include <QPointer>
#include <QQmlParserStatus>
#include <QQuickImageProvider>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

class HelperLink;

class PhoneLink : public QObject, public QQmlParserStatus
{
    Q_OBJECT
    QML_ELEMENT
    Q_INTERFACES(QQmlParserStatus)
    // "", "starting", "open", "untrusted" (not a network the person trusts:
    // the code isn't shown), "error" (errorText says why)
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString errorText READ errorText NOTIFY stateChanged)
    // The network's name, as Control Panel › Network shows it ("Home")
    Q_PROPERTY(QString network READ network NOTIFY networkChanged)
    // Until the door closes by itself; each page sent adds time
    Q_PROPERTY(int secondsLeft READ secondsLeft NOTIFY secondsLeftChanged)
    // The phone that opened the page: its model when its browser says it, or "A phone"
    Q_PROPERTY(QString joinedName READ joinedName NOTIFY joinedNameChanged)
    Q_PROPERTY(int pagesIn READ pagesIn NOTIFY pagesInChanged)
    // image://phoneqr/<id>: the code, dark on white with its quiet zone
    Q_PROPERTY(QString qrSource READ qrSource NOTIFY qrSourceChanged)
    // "192.168.1.20:47215", to show beside the code
    Q_PROPERTY(QString address READ address NOTIFY qrSourceChanged)

  public:
    explicit PhoneLink(QObject *parent = nullptr);
    ~PhoneLink() override;
    void classBegin() override {}
    void componentComplete() override;

    QString state() const { return m_state; }
    QString errorText() const { return m_error; }
    QString network() const { return m_network; }
    int secondsLeft() const { return m_left; }
    QString joinedName() const { return m_joined; }
    int pagesIn() const { return m_pages; }
    QString qrSource() const { return m_qrId.isEmpty() ? QString() : QStringLiteral("image://phoneqr/") + m_qrId; }
    QString address() const { return m_address; }

    // A new code (and key) each time; stop() closes the door and forgets the key
    Q_INVOKABLE void start();
    Q_INVOKABLE void stop();
    // A note on the phone to take page n again (n as pageArrived gave it)
    Q_INVOKABLE void askAgain(int n, const QString &label = QString());

  signals:
    void stateChanged();
    void networkChanged();
    void secondsLeftChanged();
    void joinedNameChanged();
    void pagesInChanged();
    void qrSourceChanged();
    // A page, opened: a private file (0600) in the temporary folder, usually
    // a JPEG, which is now the caller's to delete
    void pageArrived(const QString &jpegPath, int n);
    // Page n was taken after askAgain(replaces)
    void pageRetaken(int n, int replaces);
    // Something sent that wasn't locked with this code's key; it was dropped
    void pageRefused(int n, const QString &why);
    // The door closed by itself: "time", "network" (left the network), or "stopped"
    void closed(const QString &why);

  private:
    void onState(const QString &state, const QVariantMap &info);
    void onPage(int n, const QString &file, int again);
    void forgetKey();
    void setState(const QString &state);
    void tick();

    QPointer<HelperLink> m_helper;   // the app's, which may go first at the very end
    QString m_state, m_error, m_network, m_joined, m_qrId, m_address;
    int m_pages = 0, m_left = 0;
    qint64 m_expires = 0;
    QByteArray m_key;   // crypto_secretbox_KEYBYTES, only while a code shows
    QTimer m_clock;
};

// image://phoneqr/<id>: the code for a PhoneLink. The id is random and says
// nothing about the code; the code's text (with the key) stays in memory here
// and never appears in an image URL, which can end up in QML's warnings.
class PhoneQrProvider : public QQuickImageProvider
{
  public:
    PhoneQrProvider();
    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;

    static QString put(const QString &text);
    static void forget(const QString &id);
    static QString textOf(const QString &id);
    // The code, each module width pixels at least (fitting width when > 0)
    static QImage render(const QString &text, int width);
};
