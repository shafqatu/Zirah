// SPDX-License-Identifier: GPL-3.0-or-later
// The texts Delta Chat's core writes itself: the names of its own chats, the
// notes it puts in chats (someone added to a group, messages set to
// disappear), what a message is in the chat list (a picture, a voice
// message) and its own messages to the person. It's given them in the
// person's language and in Zirah's words at its start (set_stock_strings,
// chatd.cpp). The numbers are the core's (StockMessage in its stock_str.rs).
// %1$s, %2$s and %3$s are filled in by the core: names, numbers and texts.
//
// Left in the core's own English: texts Chat never shows (e-mail subjects,
// the storage and proxy pages, usage statistics, the note for people who
// used unencrypted e-mail before). The core's request for donations (193)
// is Zirah's words too: Delta Chat's makers ask, at their own link.
#include "corewords.h"

#include <QCoreApplication>

namespace chat {

namespace {

struct Word
{
    int id;
    const char *text;
};

#define W(id, text) {id, QT_TRANSLATE_NOOP("CoreWords", text)}

const Word kWords[] = {
    // What a chat or a message is, in the chat list and beside messages
    W(1, "No messages."),
    W(2, "Me"),
    W(3, "Draft"),
    W(7, "Voice message"),
    W(9, "Picture"),
    W(10, "Video"),
    W(11, "Audio"),
    W(12, "File"),
    W(23, "GIF"),
    W(28, "Not sealed."),
    W(30, "Keys"),
    W(40, "Archived chats"),
    W(66, "Location"),
    W(67, "Sticker"),
    W(68, "Messages from Chat"),
    W(69, "Saved messages"),
    W(90, "Reply"),
    W(97, "Forwarded"),
    W(114, "Messages"),
    W(170, "Messages are sealed end to end."),
    W(242, "Messages are sealed end to end."),
    W(172, "Others see this group only after you send its first message."),
    W(190, "Checking each other’s keys, please wait…"),

    // Chat's own messages to the person (its chat "Messages from Chat")
    W(70, "Chat itself writes the messages here, about its updates and problems. No one else can write in this chat."),
    W(71, "Get in contact!\n\n"
          "👋 Press + and choose “Add someone”. Send them your invitation link, or paste theirs.\n\n"
          "📱 In the same room? They can scan your QR code with Delta Chat on their phone.\n\n"
          "Only people with your invitation can reach you: no phone number or e-mail address of yours is needed."),
    W(74, "The message to %1$s couldn’t be sent."),
    W(85, "⚠️ This computer’s date or time seems to be wrong (%1$s).\n\n"
          "Put the clock right in Control Panel, so your messages arrive in the right order."),
    W(86, "⚠️ Chat on this computer may be out of date.\n\n"
          "People you chat with may have newer versions, with things yours can’t do yet. Zirah’s updates bring Chat’s new versions: look in Control Panel › Updates & Recovery."),
    W(87, "Chat can’t reach the relay.\n\nCheck the internet connection."),
    W(91, "You deleted the “Saved messages” chat.\n\nTo keep notes for yourself again, start a chat with yourself."),
    W(102, "This message keeps your devices in step.\n\nIf you see it in Delta Chat, update Delta Chat on that device."),
    W(111, "Your last message was sent."),
    W(112, "Error: %1$s"),
    W(163, "ℹ️ Your chats are on your other device now too."),
    // (the core asks once, after a while of chatting; the link is Delta Chat's own)
    W(193, "❤️ Enjoying Chat?\n\n"
           "Chat runs on Delta Chat, which is free and open source, but making it costs money. "
           "To help Delta Chat’s makers keep it free and independent for everyone, you can donate here:\n\n"
           "https://delta.chat/donate"),

    // Connection
    W(107, "Connected"),
    W(108, "Connecting…"),
    W(109, "Updating…"),
    W(110, "Sending…"),
    W(121, "Not connected"),

    // Invitations
    W(117, "%1$s invited you to join this group.\n\nWaiting for %2$s’s device to answer…"),
    W(118, "%1$s answered; waiting to be added to the group…"),
    W(203, "%1$s invited you to join this channel.\n\nWaiting for %2$s’s device to answer…"),

    // Groups
    W(124, "You changed the group’s name from “%1$s” to “%2$s”."),
    W(125, "%3$s changed the group’s name from “%1$s” to “%2$s”."),
    W(126, "You changed the group’s picture."),
    W(127, "%1$s changed the group’s picture."),
    W(128, "You added %1$s."),
    W(129, "%2$s added %1$s."),
    W(130, "You removed %1$s."),
    W(131, "%2$s removed %1$s."),
    W(132, "You left the group."),
    W(133, "%1$s left the group."),
    W(134, "You removed the group’s picture."),
    W(135, "%1$s removed the group’s picture."),
    W(173, "%1$s was added."),
    W(178, "%1$s was removed."),
    W(179, "%1$s removed you."),
    W(180, "%1$s added you."),
    W(181, "You were removed."),
    W(182, "You were added."),
    W(240, "You changed the chat’s description."),
    W(241, "%1$s changed the chat’s description."),

    // Channels
    W(200, "You left the channel."),
    W(202, "You joined the channel."),
    W(204, "The channel’s name changed from “%1$s” to “%2$s”."),
    W(205, "The channel’s picture changed."),

    // Reactions and pinned messages (in the chat list)
    W(176, "You reacted %1$s to “%2$s”"),
    W(177, "%1$s reacted %2$s to “%3$s”"),
    W(243, "You pinned a message."),
    W(244, "%1$s pinned a message."),
    W(246, "You unpinned a message."),
    W(247, "%1$s unpinned a message."),

    // Location sharing (from Delta Chat on a phone)
    W(64, "Location sharing turned on."),
    W(65, "Location sharing turned off."),
    W(136, "You turned location sharing on."),
    W(137, "%1$s turned location sharing on."),

    // Disappearing messages
    W(138, "You turned disappearing messages off."),
    W(139, "%1$s turned disappearing messages off."),
    W(140, "You set messages to disappear after %1$s seconds."),
    W(141, "%2$s set messages to disappear after %1$s seconds."),
    W(144, "You set messages to disappear after 1 hour."),
    W(145, "%1$s set messages to disappear after 1 hour."),
    W(146, "You set messages to disappear after 1 day."),
    W(147, "%1$s set messages to disappear after 1 day."),
    W(148, "You set messages to disappear after 1 week."),
    W(149, "%1$s set messages to disappear after 1 week."),
    W(150, "You set messages to disappear after %1$s minutes."),
    W(151, "%2$s set messages to disappear after %1$s minutes."),
    W(152, "You set messages to disappear after %1$s hours."),
    W(153, "%2$s set messages to disappear after %1$s hours."),
    W(154, "You set messages to disappear after %1$s days."),
    W(155, "%2$s set messages to disappear after %1$s days."),
    W(156, "You set messages to disappear after %1$s weeks."),
    W(157, "%2$s set messages to disappear after %1$s weeks."),
    W(158, "You set messages to disappear after 1 year."),
    W(159, "%1$s set messages to disappear after 1 year."),

    // Calls (from Delta Chat on a phone; Chat answers calls in a later version)
    W(196, "Declined call"),
    W(197, "Cancelled call"),
    W(198, "Missed call"),
    W(232, "Outgoing call"),
    W(233, "Outgoing video call"),
    W(234, "Incoming call"),
    W(235, "Incoming video call"),
};

#undef W

} // namespace

QJsonObject coreWords()
{
    QJsonObject words;
    for (const Word &w : kWords) words.insert(QString::number(w.id), QCoreApplication::translate("CoreWords", w.text));
    // Setting up failed: the window says what it couldn't do, the core only why
    words.insert(QStringLiteral("84"), QStringLiteral("%1$s"));
    return words;
}

} // namespace chat
