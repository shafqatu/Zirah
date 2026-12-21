// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// What the two computers may say to each other while a friend helps
// (CONTRACT.md, "What the two may say"). zirah-friend-line has checked each
// message already; it reads a stranger's network, so it counts as a stranger
// too, and what it passes on is checked here again before anything is done
// with it.
#include <QJsonArray>
#include <QJsonObject>
#include <QString>

namespace friendwire
{
enum class From { Friend, Helped };   // who said it: the one who helps, the one who is helped

constexpr int kMaxName = 40, kMaxText = 280, kMaxPoints = 64, kMaxRects = 8, kMaxKey = 248;
constexpr qint64 kMaxFile = 100LL << 20;
constexpr int kMaxChunk = 16 * 1024;

/** Exactly one of that side's messages, with its fields and nothing else. */
bool right(const QJsonObject &message, From who);

/** Plain words: no control signs, nothing that turns the text round, not blank. */
bool plainWords(const QString &text, int most, bool lines = false);
/** A person's name as it may be shown. */
bool goodName(const QString &name);
/** A file's name that is one plain name in one folder, not hidden. */
bool goodFileName(const QString &name);
}
