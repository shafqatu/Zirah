#include "sharecard.h"
#include "fullframes.h"
#include "thumbnails.h"

#include <LayerShellQt/Window>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQuickWindow>
#include <QTimer>

#include <cstdio>

namespace portal
{
ShareCard *ShareCard::s_instance = nullptr;

ShareCard::ShareCard(QQmlEngine *engine, GrabberFactory grabbers, ThumbnailProvider *thumbs, bool demo, QObject *parent)
    : QObject(parent), m_engine(engine), m_grabbers(std::move(grabbers)), m_provider(thumbs), m_demo(demo)
{
    s_instance = this;
}

ShareCard::~ShareCard()
{
    hide();
    if (s_instance == this) s_instance = nullptr;
}

ShareCard *ShareCard::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(s_instance, QJSEngine::CppOwnership);
    return s_instance;
}

QString ShareCard::kind() const
{
    if (!m_current) return QStringLiteral("screencast");
    switch (m_current->question.kind) {
    case Question::Screenshot: return QStringLiteral("screenshot");
    case Question::Access: return QStringLiteral("access");
    default: return QStringLiteral("screencast");
    }
}

QString ShareCard::title() const { return m_current ? m_current->question.title : QString(); }
QString ShareCard::subtitle() const { return m_current ? m_current->question.subtitle : QString(); }
QString ShareCard::body() const { return m_current ? m_current->question.body : QString(); }
QString ShareCard::accessIcon() const { return m_current ? m_current->question.icon : QString(); }
QString ShareCard::denyLabel() const { return m_current ? m_current->question.denyLabel : QString(); }
QString ShareCard::grantLabel() const { return m_current ? m_current->question.grantLabel : QString(); }

QVariantList ShareCard::choices() const
{
    QVariantList out;
    if (!m_current) return out;
    for (const Choice &c : m_current->question.choices) {
        QVariantList options;
        for (const StringPair &o : c.options) options << QVariantMap{{"id", o.first}, {"label", o.second}};
        out << QVariantMap{{"id", c.id}, {"label", c.label}, {"options", options}, {"initial", c.initial}};
    }
    return out;
}

QString ShareCard::appName() const { return m_current ? m_current->question.app.name : QString(); }
QString ShareCard::appId() const { return m_current ? m_current->question.app.id : QString(); }
QString ShareCard::appIcon() const { return m_current ? m_current->question.app.icon : QString(); }
bool ShareCard::offerWindows() const { return m_current && m_current->question.offerWindows; }
bool ShareCard::offerScreens() const { return m_current && m_current->question.offerScreens; }
QString ShareCard::preselect() const { return m_current ? m_current->question.preselect : QString(); }
QString ShareCard::rule() const { return m_current ? m_current->question.rule : QStringLiteral("ask"); }
bool ShareCard::canRemember() const { return m_current && !m_current->question.app.key.isEmpty(); }

int ShareCard::ask(const Question &question, std::function<void(const Answer &)> done)
{
    const int id = ++m_next;
    m_queue.append({id, question, std::move(done)});
    if (!m_current) showNext();
    return id;
}

void ShareCard::cancel(int id)
{
    if (m_current && m_current->id == id) {
        m_current.reset();
        hide();
        QTimer::singleShot(0, this, &ShareCard::showNext);
        return;
    }
    m_queue.removeIf([id](const Pending &p) { return p.id == id; });
}

void ShareCard::answer(bool share, const QString &key, const QString &rule, bool sound)
{
    if (!m_current) return;
    const Pending p = *m_current;
    m_current.reset();
    hide();
    Answer a;
    a.share = share;
    a.key = key;
    a.rule = rule == QLatin1String("allow") ? QStringLiteral("allow") : QStringLiteral("ask");
    a.sound = sound;
    if (p.done) p.done(a);
    QTimer::singleShot(0, this, &ShareCard::showNext);
}

void ShareCard::answerChoices(bool grant, const QVariantMap &choices)
{
    if (!m_current) return;
    const Pending p = *m_current;
    m_current.reset();
    hide();
    Answer a;
    a.share = grant;
    a.choices = choices;
    if (p.done) p.done(a);
    QTimer::singleShot(0, this, &ShareCard::showNext);
}

void ShareCard::showNext()
{
    if (m_current || m_queue.isEmpty()) return;
    m_current = m_queue.takeFirst();
    const Question &q = m_current->question;
    m_windows.clear();
    m_screens.clear();
    for (const Source &w : q.windows)
        m_windows << QVariantMap{{"key", w.key}, {"title", w.title}, {"appId", w.app.isEmpty() ? w.appId : w.app},
                                 {"icon", w.icon}, {"appName", w.appName}};
    for (const Source &s : q.screens)
        m_screens << QVariantMap{{"key", s.key}, {"title", s.title},
                                 {"detail", s.pixels.isValid() ? QStringLiteral("%1 × %2").arg(s.pixels.width()).arg(s.pixels.height()) : QString()}};
    m_provider->clear();
    m_thumbCount = 0;
    emit changed();
    emit thumbsChanged();
    startThumbnails();

    if (!m_component) m_component = new QQmlComponent(m_engine, QStringLiteral("Zirah.Portal"), QStringLiteral("ShareCard"), this);
    auto *window = qobject_cast<QQuickWindow *>(m_component->create());
    if (!window) {
        qWarning("xdg-desktop-portal-zirah: the card didn't load: %s", qPrintable(m_component->errorString()));
        answer(false, {}, QStringLiteral("ask"), false);
        return;
    }
    m_window = window;
    if (QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) {
        using LW = LayerShellQt::Window;
        LW *lw = LW::get(window);
        lw->setScope(QStringLiteral("zirah-capture-hidden-portal"));
        lw->setLayer(LW::LayerOverlay);
        lw->setAnchors(LW::Anchors(LW::AnchorTop | LW::AnchorBottom | LW::AnchorLeft | LW::AnchorRight));
        // 0: below the top bar, which stays lit (its Stop works the same as ever)
        lw->setExclusiveZone(0);
        lw->setKeyboardInteractivity(LW::KeyboardInteractivityExclusive);
        // On the screen the person is using
        lw->setScreenConfiguration(LW::ScreenFromCompositor);
    }
    zirah::paintWholeFrames(window);
    window->show();
}

void ShareCard::hide()
{
    if (m_worker) {
        m_worker->requestInterruption();
        m_worker = nullptr;   // it goes by itself when done
    }
    if (m_window) {
        m_window->hide();
        m_window->deleteLater();
        m_window = nullptr;
    }
}

void ShareCard::startThumbnails()
{
    const Question &q = m_current->question;
    if (q.kind == Question::Access) return;
    if (m_demo) {
        // Drawn stand-ins: the demo has no screen to read
        const QColor accent(37, 99, 235);
        for (int i = 0; i < q.windows.size(); ++i)
            m_provider->set(q.windows.at(i).key, drawnWindow({480, 300}, i != 1, 5 - i % 2, accent));
        for (const Source &s : q.screens) {
            QImage screen(480, 300, QImage::Format_ARGB32_Premultiplied);
            screen.fill(QColor(0xE3, 0xEB, 0xF7));
            m_provider->set(s.key, screen);
        }
        ++m_thumbCount;
        emit thumbsChanged();
        return;
    }
    QList<ThumbnailWorker::Job> jobs;
    for (const Source &w : q.windows) jobs.append({w.key, w.target});
    for (const Source &s : q.screens) jobs.append({s.key, s.target});
    auto *worker = new ThumbnailWorker(m_grabbers, jobs, m_provider);
    connect(worker, &ThumbnailWorker::arrived, this, [this, worker] {
        if (worker != m_worker) return;   // an earlier card's pictures
        ++m_thumbCount;
        emit thumbsChanged();
    });
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    m_worker = worker;
    worker->start();
}

void ShareCard::showDemo(const QString &kind)
{
    Question q;
    if (kind == QLatin1String("access")) {
        // What xdg-desktop-portal asks before an app may use the camera
        q.kind = Question::Access;
        q.app.name = QStringLiteral("Meetly");
        q.title = QStringLiteral("Allow Meetly to Use the Camera?");
        q.subtitle = QStringLiteral("Meetly wants to access camera devices.");
        q.body = QStringLiteral("Camera access can be changed at any time from the privacy settings.");
        q.icon = QStringLiteral("camera-web-symbolic");
        q.choices = {Choice{QStringLiteral("remember"), QStringLiteral("Remember this choice"), {}, QStringLiteral("true")}};
        ask(q, [this](const Answer &a) {
            std::printf("demo answer: grant=%d choices=%s\n", a.share, qPrintable(QStringList(a.choices.keys()).join(',')));
            std::fflush(stdout);
            emit demoAnswered();
        });
        return;
    }
    q.kind = kind == QLatin1String("screenshot") ? Question::Screenshot : Question::ScreenCast;
    q.app.name = QStringLiteral("Meetly");
    q.app.key = QStringLiteral("com.example.Meetly");
    q.offerWindows = q.kind == Question::ScreenCast;
    q.offerScreens = true;
    auto window = [](int id, const QString &app, const QString &title, const QString &appName) {
        Source s;
        s.key = QStringLiteral("window:%1").arg(id);
        s.app = app;
        s.appId = app;
        s.icon = app;
        s.title = title;
        s.appName = appName;
        return s;
    };
    if (q.offerWindows)
        q.windows = {window(1, QStringLiteral("org.zirah.Files"), QStringLiteral("Files"), QStringLiteral("Files")),
                     window(2, QStringLiteral("org.zirah.Notes"), QStringLiteral("release-checklist.txt"), QStringLiteral("Notes")),
                     window(3, QStringLiteral("org.zirah.Mail"), QStringLiteral("Mail"), QStringLiteral("Mail"))};
    Source screen;
    screen.key = QStringLiteral("screen:DEMO-1");
    screen.title = QStringLiteral("Screen");
    screen.pixels = {1920, 1080};
    q.screens = {screen};
    q.preselect = q.offerWindows ? QStringLiteral("window:2") : screen.key;
    q.rule = QStringLiteral("ask");
    ask(q, [this](const Answer &a) {
        std::printf("demo answer: share=%d key=%s rule=%s\n", a.share, qPrintable(a.key), qPrintable(a.rule));
        std::fflush(stdout);
        emit demoAnswered();
    });
}
}
