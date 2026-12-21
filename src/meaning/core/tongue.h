#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// Which language a text is in, for "in English" beside a result and for what
// search by meaning can promise: by its letters, then by its commonest small
// words. Only when it's clear: "" otherwise, and then nothing is claimed.
#include <QString>

namespace zirah::meaning
{
/** "en", "de", "ur", "ps", … or "" when it isn't clear */
QString tongue(const QString &text);
/** Its name in the language Zirah speaks ("English", "Urdu"), "" for "" */
QString tongueName(const QString &code);
/** How well the model knows it (measured 18 Dec 2026, docs/design.md): 2 well, 1 less, 0 too little to count on */
int knows(const QString &code);
}
