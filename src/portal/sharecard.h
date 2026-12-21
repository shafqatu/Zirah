#pragma once
// Zirah's card when an app asks to see the screen (the canvas board
// "Screenshot & Recording" › App asks): "Meetly wants to see your screen",
// A window / The whole screen with pictures of each, protected windows never
// offered, Next time (Ask every time / Always allow), Don't allow / Share.
// The same card asks "Meetly wants a screenshot" with the screen's picture.
//
// It is a full-screen layer surface over everything but the top bar, the
// screen dimmed behind the card, with the keyboard to itself. Its namespace
// starts with zirah-capture-hidden, so it never appears in a capture (a share
// already running elsewhere doesn't see the pictures on it). QML: "Ask".
#include "asker.h"

#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QVariantList>

#include <optional>

class QQuickWindow;
class QQmlComponent;

namespace portal
{
class ThumbnailProvider;
class ThumbnailWorker;

class ShareCard : public QObject, public Asker
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Ask)
    QML_SINGLETON
    Q_PROPERTY(QString kind READ kind NOTIFY changed)              // "screencast", "screenshot" or "access"
    Q_PROPERTY(QString appName READ appName NOTIFY changed)
    Q_PROPERTY(QString appId READ appId NOTIFY changed)
    Q_PROPERTY(QString appIcon READ appIcon NOTIFY changed)
    Q_PROPERTY(bool offerWindows READ offerWindows NOTIFY changed)
    Q_PROPERTY(bool offerScreens READ offerScreens NOTIFY changed)
    Q_PROPERTY(QVariantList windows READ windows NOTIFY changed)   // [{key, title, appId, icon}]
    Q_PROPERTY(QVariantList screens READ screens NOTIFY changed)   // [{key, title, detail}]
    Q_PROPERTY(QString preselect READ preselect NOTIFY changed)
    Q_PROPERTY(QString rule READ rule NOTIFY changed)              // "ask" or "allow"
    Q_PROPERTY(bool canRemember READ canRemember NOTIFY changed)
    Q_PROPERTY(bool soundSupported READ soundSupported CONSTANT)
    Q_PROPERTY(int thumbs READ thumbs NOTIFY thumbsChanged)        // grows as pictures arrive
    Q_PROPERTY(bool demo READ demo CONSTANT)
    // Access questions: xdg-desktop-portal's words and extra choices
    Q_PROPERTY(QString title READ title NOTIFY changed)
    Q_PROPERTY(QString subtitle READ subtitle NOTIFY changed)
    Q_PROPERTY(QString body READ body NOTIFY changed)
    Q_PROPERTY(QString accessIcon READ accessIcon NOTIFY changed)
    Q_PROPERTY(QString denyLabel READ denyLabel NOTIFY changed)
    Q_PROPERTY(QString grantLabel READ grantLabel NOTIFY changed)
    Q_PROPERTY(QVariantList choices READ choices NOTIFY changed)   // [{id, label, options: [{id, label}], initial}]

  public:
    ShareCard(QQmlEngine *engine, GrabberFactory grabbers, ThumbnailProvider *thumbs, bool demo, QObject *parent = nullptr);
    ~ShareCard() override;
    /** QML's "Ask": the one ShareCard, made in main() before any card loads. */
    static ShareCard *create(QQmlEngine *, QJSEngine *);

    int ask(const Question &question, std::function<void(const Answer &)> done) override;
    void cancel(int id) override;

    QString kind() const;
    QString appName() const;
    QString appId() const;
    QString appIcon() const;
    bool offerWindows() const;
    bool offerScreens() const;
    QVariantList windows() const { return m_windows; }
    QVariantList screens() const { return m_screens; }
    QString preselect() const;
    QString rule() const;
    bool canRemember() const;
    // The ScreenCast portal carries pictures only, so an app can't be handed a
    // window's sound this way; the switch stays hidden until Zirah can.
    bool soundSupported() const { return false; }
    int thumbs() const { return m_thumbCount; }
    bool demo() const { return m_demo; }
    QString title() const;
    QString subtitle() const;
    QString body() const;
    QString accessIcon() const;
    QString denyLabel() const;
    QString grantLabel() const;
    QVariantList choices() const;

    /** The person's answer, from the card. */
    Q_INVOKABLE void answer(bool share, const QString &key, const QString &rule, bool sound);
    /** An Access question's answer, with the extra choices (id → value). */
    Q_INVOKABLE void answerChoices(bool grant, const QVariantMap &choices);

    /** The demo card (snapshots): a sample app asking, with drawn windows. */
    void showDemo(const QString &kind);

  signals:
    void changed();
    void thumbsChanged();
    void demoAnswered();

  private:
    struct Pending
    {
        int id;
        Question question;
        std::function<void(const Answer &)> done;
    };
    void showNext();
    void hide();
    void startThumbnails();

    QQmlEngine *m_engine;
    GrabberFactory m_grabbers;
    ThumbnailProvider *m_provider;
    bool m_demo;
    int m_next = 0;
    QList<Pending> m_queue;
    std::optional<Pending> m_current;
    QVariantList m_windows, m_screens;
    QQmlComponent *m_component = nullptr;
    QPointer<QQuickWindow> m_window;
    QPointer<ThumbnailWorker> m_worker;
    int m_thumbCount = 0;
    static ShareCard *s_instance;
};
}
