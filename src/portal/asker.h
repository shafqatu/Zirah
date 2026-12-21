#pragma once
// Asking the person. The real program shows Zirah's card (sharecard.h); the
// tests answer by themselves. One question is shown at a time; the rest wait.
#include "appinfo.h"
#include "dbustypes.h"
#include "sources.h"

#include <QVariantMap>

#include <functional>

namespace portal
{
struct Question
{
    // Access: xdg-desktop-portal's own yes/no questions (the camera, the location)
    enum Kind { ScreenCast, Screenshot, Access };
    Kind kind = ScreenCast;
    AppInfo app;
    bool offerWindows = false;
    bool offerScreens = true;
    QList<Source> windows;   // already without protected windows
    QList<Source> screens;
    QString preselect;       // a source's key
    QString rule;            // "ask" or "allow": what Next time shows
    // Access: the words xdg-desktop-portal sends, and its extra questions
    QString title, subtitle, body, icon, denyLabel, grantLabel;
    Choices choices;
};

struct Answer
{
    bool share = false;
    QString key;             // the chosen source (ScreenCast)
    QString rule;            // Next time: "ask" or "allow"
    bool sound = false;
    QVariantMap choices;     // Access: choice id → the value picked
};

class Asker
{
  public:
    virtual ~Asker() = default;
    /** Shows the question; done is called once, unless cancel(id) comes first. */
    virtual int ask(const Question &question, std::function<void(const Answer &)> done) = 0;
    virtual void cancel(int id) = 0;
};
}
