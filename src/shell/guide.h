#pragma once
// The professor's pen on the real screen (docs/design.md "The tour and Zirah
// Help"): the tour a new person is offered once, and Help's "Show me on my
// screen". GuideHost.qml decides what is marked and when it goes on; here is
// what that needs from C++:
//
//   - A mark in an app's window is drawn by the app (src/common/helpmark.h):
//     the shell writes what to look for to ~/.config/zirah/mark.json, and the
//     app says over D-Bus when it was pressed (the sealed apps can't: there
//     the card waits for Next). The file goes when the mark does.
//   - A mark on the shell's own things (the top bar, the dock, the launcher, a
//     panel) is a small window of its own over them (GuideMark.qml). It takes
//     no clicks; this class hears a press on what's under it.
//
// Nothing is dimmed, blocked or held back, and only the tour's "Do it for me"
// does anything on its own.
#include <QObject>
#include <QQuickItem>
#include <QPointer>
#include <QRectF>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;


class Guide : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // The tour is waiting for a click on his face: the top bar hands it over
    Q_PROPERTY(bool wantsFace MEMBER m_wantsFace NOTIFY changed)
    // The tour or a Help page is being shown (other cards keep out of its corner)
    Q_PROPERTY(bool busy MEMBER m_busy NOTIFY changed)
    // Where the mark is in the app's window, as the app said it: { app, x, y, width, height }, or {}
    Q_PROPERTY(QVariantMap placed READ placed NOTIFY placedChanged)

public:
    explicit Guide(QObject *parent = nullptr);
    ~Guide() override;
    static Guide *instance();
    static Guide *create(QQmlEngine *, QJSEngine *);

    /** Mark the first of these words in an app's window (desktop id); once it's shown. */
    Q_INVOKABLE void markInApp(const QString &app, const QStringList &find);
    /** A press inside `item` (one of the shell's own) counts as pressing what's marked. */
    Q_INVOKABLE void listen(QQuickItem *item);
    Q_INVOKABLE void clear();
    /** Something with these words in one of the shell's open windows: the item, or null. */
    Q_INVOKABLE QQuickItem *find(QObject *window, const QStringList &words) const;
    /** Zirah Help: "app:…", "page:…", "find:<page of Help>" or "". Anything else is left alone. */
    Q_INVOKABLE void openHelp(const QString &about);
    /** The home folders still named in another language (homefolders.h): [{ key, from, to }] */
    Q_INVOKABLE QVariantList foldersToRename() const;
    /** Renames them: { stayed: [names], moved: { old path: new path } } */
    Q_INVOKABLE QVariantMap renameFolders();
    /** "Keep these names" */
    Q_INVOKABLE void keepFolderNames();
    /** The language's comma between a list's items: ", ", "، " (Urdu, Arabic), "、" (Chinese) */
    Q_INVOKABLE QString listComma() const;

    void showPage(const QString &page, int step);
    void markPressed(int n);
    void markPlaced(int n, const QRect &at);
    QVariantMap placed() const { return m_placed; }

signals:
    void changed();
    void placedChanged();
    void pressed();                                     // what's marked was pressed
    void showRequested(const QString &page, int step);  // Help's "Show me on my screen"
    void tourRequested();
    void faceClicked();
    void keyPressed();                                  // Super+F1
    void asked(const QString &question);                // a question handed to his card
    void askedAboutWeek(const QString &week);           // from his weekly report: his card, about that week

protected:
    bool eventFilter(QObject *object, QEvent *e) override;

private:
    void write();
    bool m_wantsFace = false, m_busy = false;
    int m_n = 0;
    QString m_app;
    QVariantMap m_placed;
    QStringList m_find;
    QPointer<QQuickItem> m_item;
    QTimer m_renew;   // while a mark is up its file is kept from running out
};
