// SPDX-License-Identifier: GPL-3.0-or-later
// What went wrong with an answer, from llama-server's own English, and a
// model that fails question after question. Header-only, so the tests can
// check it without the engine.
#pragma once

#include <QString>

namespace aitrouble {

// Too long for the model; the model's output unreadable in its own chat format
// (the engine is fine); a step of the model that the engine couldn't work out
// on its device (llama-server's "Compute error.", or the Vulkan driver's own
// exception); anything else
enum class Trouble { TooLong, Garbled, Compute, Other };

inline Trouble of(const QString &why)
{
    const QString low = why.toLower();
    if (low.contains(QLatin1String("context")) && (low.contains(QLatin1String("exceed")) || low.contains(QLatin1String("too long")) || low.contains(QLatin1String("n_ctx"))))
        return Trouble::TooLong;
    // The model wrote something its chat format can't hold (gpt-oss calling a
    // tool it hasn't got, or its thinking cut off at the length limit)
    if (low.contains(QLatin1String("does not match the expected")) || low.contains(QLatin1String("failed to parse")))
        return Trouble::Garbled;
    // llama_decode() failed: "Compute error." (the backend couldn't run the
    // graph), "Invalid input batch."; or ggml's Vulkan part threw
    // (vk::DeviceLostError, vk::OutOfDeviceMemoryError), which llama-server
    // passes on as "got exception: vk::…"
    if (low.contains(QLatin1String("compute error")) || low.contains(QLatin1String("invalid input batch")) || low.contains(QLatin1String("vk::"))
        || low.contains(QLatin1String("errordevicelost")) || low.contains(QLatin1String("erroroutofdevicememory")) || low.contains(QLatin1String("ggml_vulkan")))
        return Trouble::Compute;
    return Trouble::Other;
}

// One model failing, question after question (29 Dec 2026: Muse Glimmer 1.5
// on the Acer, "Ask again in a moment" every time): the run of failures of
// the model in use. Any answer that comes through ends it; another model
// starts a new one.
struct FailRun {
    QString model;
    int count = 0;
    // One more failure by this model: how many in a row now
    int add(const QString &m)
    {
        if (m != model) {
            model = m;
            count = 0;
        }
        return ++count;
    }
    void clear() { count = 0; }
};

// From the second failure in a row on: what to do, instead of asking again
constexpr int kFailsToSay = 2;

inline QString keepsFailing(const QString &modelName)
{
    const QString name = modelName.trimmed().isEmpty() ? QStringLiteral("this model") : modelName.trimmed();
    return QStringLiteral("The professor couldn’t answer with %1 twice in a row: it may not work with Zirah’s AI engine yet. "
                          "Choose another model in the Models menu or in Control Panel › Professor.").arg(name);
}

}   // namespace aitrouble
