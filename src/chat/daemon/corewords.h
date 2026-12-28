// SPDX-License-Identifier: GPL-3.0-or-later
// The texts Delta Chat's core writes itself, in the person's language and in
// Zirah's words (corewords.cpp): given to the core at its start.
#pragma once

#include <QJsonObject>

namespace chat {

// {"number": "text"} for set_stock_strings
QJsonObject coreWords();

} // namespace chat
