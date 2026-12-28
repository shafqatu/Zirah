// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-chat: Zirah Chat, messages sealed end to end, through chatmail relays,
// on Delta Chat's core (../README.md). The window draws the chats; Zirah Chat's
// service (zirah-chatd) runs the core and keeps it running when it's closed.
//
//   zirah-chat                 the window
//   zirah-chat --open A:C      at chat C of profile A (a notification's Open)
//
// Sealed (src/common/seal.h, spec "chat"): no network and no D-Bus in here;
// one window at a time over its own socket (src/common/instancesocket.h).
#include "activation.h"
#include "chatapp.h"
#include "fullframes.h"
#include "instancesocket.h"
#include "seal.h"
#include "zirahapp.h"

#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>

int main(int argc, char *argv[])
{
    zirah::seal("chat", argc, argv);
    zirah::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName("zirah-chat");
    app.setOrganizationName("Zirah");
    app.setApplicationDisplayName(QObject::tr("Zirah Chat"));
    app.setDesktopFileName("org.zirah.Chat");
    QIcon::setFallbackThemeName("Adwaita");
    QIcon::setThemeName("Papirus");
    zirah::useActivationTokens();

    const QStringList args = app.arguments().mid(1);
    // One window at a time: a second start hands over what it was asked to show
    zirah::InstanceSocket instance(QStringLiteral("zirah-chat"));
    if (instance.handOverOrListen(args, [](const QStringList &more) { ChatApp::instance()->handleArguments(more); })) return 0;

    ChatApp *chat = ChatApp::instance();
    chat->setOptions(args);

    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    chat->start();
    engine.loadFromModule("Zirah.Chat", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    zirah::paintWholeFramesForAllWindows();
    zirah::snapshotIfAsked();
    return app.exec();
}
