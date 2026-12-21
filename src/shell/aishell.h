#pragma once
// The shell's side of the built-in assistant, for QML as the singleton
// AiShell (the assistant itself is Ai, src/common/aiclient.h): starting Ask
// Zirah from the launcher's "Ask Professor" row and the AI panel, the way the
// launcher starts apps (common/opener.h), and telling questions from searches.
#include <QObject>
#include <QtQml/qqmlregistration.h>

class AiShell : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(AiShell)
    QML_SINGLETON

public:
    using QObject::QObject;

    // Ask Professor, asking this at once
    Q_INVOKABLE bool ask(const QString &question) const;
    // Ask Professor's window, or its past answers
    Q_INVOKABLE bool open() const;
    Q_INVOKABLE bool openHistory() const;
    // Stop the answer Ask Professor is waiting for (the service takes Stop only
    // from whoever asked)
    Q_INVOKABLE void stopAsk() const;
    // Words that read like a question: they end with "?", or start with how,
    // what, why, when, where, who, which, can, should, is, are, do, does,
    // explain or help
    Q_INVOKABLE bool looksLikeQuestion(const QString &text) const;

private:
    bool start(const QStringList &args) const;
};
