#pragma once
// Control Panel › Environment & Aliases.
//
// Variables for all programs go to ~/.config/environment.d/50-zirah.conf,
// which the user's service manager reads (apps the shell starts get them),
// and every variable goes to ~/.config/zirah/environment.zsh, which
// Terminal's zsh reads. Aliases go to ~/.config/zirah/aliases.zsh.
// Values may refer to other variables ($PATH, ${HOME}); nothing else in
// them is run or expanded.
#include <QObject>
#include <QQmlEngine>
#include <QVariantList>

class EnvironmentEditor : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Environment)
    QML_SINGLETON
    Q_PROPERTY(QString variablesFile READ variablesFile CONSTANT)
    Q_PROPERTY(QString aliasesFile READ aliasesFile CONSTANT)

  public:
    explicit EnvironmentEditor(QObject *parent = nullptr);
    QString variablesFile() const;
    QString aliasesFile() const;

    /** [{ name, value, scope: "all" | "terminal" }] */
    Q_INVOKABLE QVariantList variables() const;
    /** [{ name, command }] */
    Q_INVOKABLE QVariantList aliases() const;

    /** What a row means or why it can't be saved: { text, kind: ok|warn|bad|none } */
    Q_INVOKABLE QVariantMap checkVariable(const QString &name, const QString &value, const QStringList &otherNames) const;
    Q_INVOKABLE QVariantMap checkAlias(const QString &name, const QString &command, const QStringList &otherNames) const;

    // ---- the search path (PATH) ----
    /** { before: [paths], after: [paths] }: your folders around Zirah's, from the saved PATH. */
    Q_INVOKABLE QVariantMap pathFolders() const;
    /** Zirah's own folders, in order: [{ path, count }] */
    Q_INVOKABLE QVariantList systemFolders() const;
    /** What a folder of yours means: { text, kind, count }. first: searched before Zirah's. */
    Q_INVOKABLE QVariantMap checkFolder(const QString &path, bool first, const QStringList &others) const;
    /** Where a command would come from: [{ path, note, runs }] */
    Q_INVOKABLE QVariantList which(const QString &command, const QStringList &before, const QStringList &after) const;
    /** Save the search path (keeps the other variables). "" or why not. */
    Q_INVOKABLE QString savePath(const QStringList &before, const QStringList &after);

    /** Save every row; "" or why nothing was saved. */
    Q_INVOKABLE QString saveVariables(const QVariantList &rows);
    Q_INVOKABLE QString saveAliases(const QVariantList &rows);

  private:
    QString zshFile() const;
};
