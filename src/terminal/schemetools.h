// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Colour schemes and background pictures for Zirah Terminal (0.9.6 Looks):
// other terminals' colour files in and out (L3), a scheme from a picture's
// own colours (L4), contrast checks, and the background picture made ready on
// a worker thread, scaled, softened and faded so text over it reads (L1).
//
// A scheme is a map shaped like the SCHEMES entries in Looks.js:
// { name, kind: "dark"|"light", bg, fg, cursor, selection, selectionText: "",
//   palette: [16 "#RRGGBB"] } (black, red, green, yellow, blue, magenta,
// cyan, white, then the bright eight).
#include <QColor>
#include <QHash>
#include <QObject>
#include <QQmlEngine>
#include <QThreadPool>
#include <QVariantList>
#include <QVariantMap>

#include <atomic>
#include <memory>

class SchemeTools : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

  public:
    explicit SchemeTools(QObject *parent = nullptr);
    ~SchemeTools() override;
    static SchemeTools *instance();
    static SchemeTools *create(QQmlEngine *, QJSEngine *);

    // The colour files Zirah reads and writes: [{ id, name, ext }] (ext with
    // its dot; Ghostty's themes have none)
    Q_INVOKABLE QVariantList formats() const;
    // { ok, error, format, scheme }: the format is found from what's inside
    Q_INVOKABLE QVariantMap readFile(const QString &path) const;
    // "" once saved, else what went wrong, in a sentence
    Q_INVOKABLE QString writeFile(const QVariantMap &scheme, const QString &format, const QString &path) const;
    // A scheme from a picture's own colours, each readable on its page.
    // { error } alone when the picture can't be used
    Q_INVOKABLE QVariantMap fromPicture(const QString &path, bool dark) const;
    // WCAG 2 contrast ratio, 1..21
    Q_INVOKABLE double contrast(const QColor &a, const QColor &b) const;
    // c with only its lightness changed, until it reaches target against bg
    Q_INVOKABLE QColor fix(const QColor &c, const QColor &bg, double target = 4.5) const;
    // A background picture made ready on a worker thread. Returns an id at
    // once; prepared() or failed() follow under it. A newer request with the
    // same key silences older ones. Request: { path, key, width, height,
    // fit: fill|fit|centre|tile, page, text, fade 0..0.9, soften 0..20,
    // mono, adaptive (true) }. Result: { file, minContrast, before,
    // curve: [40], width, height }
    Q_INVOKABLE QString prepare(const QVariantMap &request);

  signals:
    void prepared(const QString &id, const QVariantMap &result);
    void failed(const QString &id, const QString &why);

  private:
    // Two at a time: a slider being dragged must not take every core
    QThreadPool m_pool;
    quint64 m_next = 0;
    // Each key's newest request; workers read it to give up early
    QHash<QString, std::shared_ptr<std::atomic<quint64>>> m_turns;
};
