#pragma once

#include <QDateTime>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <functional>

class QProcess;

// Corvus Sync: the vault as a private GitHub repository. Changes are
// committed once writing pauses, pushed every few minutes and when Corvus
// closes, and other computers' changes are merged in on open and on every
// push. When two computers changed the same note, both versions are kept:
// this computer's in place, the other's beside it as "Note (conflict ...)".
//
// Everything runs through the git and gh command-line tools, so credentials
// stay in gh's keyring and the user's git configuration. Nothing blocks the
// interface except the last push when Corvus quits (at most a few seconds).
class VaultSync : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString root READ root WRITE setRoot NOTIFY rootChanged)
    Q_PROPERTY(bool enabled READ enabled NOTIFY stateChanged)
    Q_PROPERTY(bool repository READ repository NOTIFY stateChanged)
    // off, idle, pending, syncing, offline, error
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString message READ message NOTIFY stateChanged)
    Q_PROPERTY(QString remoteUrl READ remoteUrl NOTIFY stateChanged)
    Q_PROPERTY(QDateTime lastSync READ lastSync NOTIFY stateChanged)
    Q_PROPERTY(int conflicts READ conflicts NOTIFY stateChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool ghInstalled READ ghInstalled NOTIFY accountChanged)
    Q_PROPERTY(bool gitInstalled READ gitInstalled NOTIFY accountChanged)
    Q_PROPERTY(QString account READ account NOTIFY accountChanged)
    Q_PROPERTY(QString deviceCode READ deviceCode NOTIFY accountChanged)
    Q_PROPERTY(int commitDelay READ commitDelay WRITE setCommitDelay NOTIFY settingsChanged)
    Q_PROPERTY(int pushMinutes READ pushMinutes WRITE setPushMinutes NOTIFY settingsChanged)
    Q_PROPERTY(bool syncSettings READ syncSettings WRITE setSyncSettings NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList history READ history NOTIFY historyChanged)
    Q_PROPERTY(QVariantList repos READ repos NOTIFY reposChanged)

public:
    explicit VaultSync(QObject *parent = nullptr);
    ~VaultSync() override;

    QString root() const { return m_root; }
    void setRoot(const QString &root);
    bool enabled() const { return m_enabled; }
    bool repository() const;
    QString state() const { return m_state; }
    QString message() const { return m_message; }
    QString remoteUrl() const { return m_remote; }
    QDateTime lastSync() const { return m_lastSync; }
    int conflicts() const { return m_conflicts; }
    bool busy() const { return m_busy; }
    bool ghInstalled() const { return m_gh; }
    bool gitInstalled() const { return m_git; }
    QString account() const { return m_account; }
    QString deviceCode() const { return m_deviceCode; }
    int commitDelay() const { return m_commitDelay; }
    void setCommitDelay(int seconds);
    int pushMinutes() const { return m_pushMinutes; }
    void setPushMinutes(int minutes);
    bool syncSettings() const { return m_syncSettings; }
    void setSyncSettings(bool on);
    QVariantList history() const { return m_history; }
    QVariantList repos() const { return m_repos; }

    // Finds gh and git and who gh is signed in as.
    Q_INVOKABLE void refreshAccount();
    // gh's browser sign-in: shows a one-time code and opens the device page.
    Q_INVOKABLE void signIn();
    // Makes the vault a repository, creates a private GitHub repository for
    // it and pushes everything.
    Q_INVOKABLE void connectNew(const QString &name, bool isPrivate = true);
    // Connects the vault to a repository that already exists (any git URL or
    // owner/name), merging what is there with what is here.
    Q_INVOKABLE void connectExisting(const QString &remote);
    Q_INVOKABLE void syncNow();
    // Called when a note is saved, so the commit waits for the writing pause.
    Q_INVOKABLE void noteSaved();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void resume();
    // Stops syncing this vault. The repository and GitHub copy are left as they are.
    Q_INVOKABLE void disconnectVault();
    // The user's vault repositories on GitHub, for restoring on a new computer.
    Q_INVOKABLE void listRepos();
    // Clones `repo` into `destination` (a folder that does not exist yet or is
    // empty), turns sync on there and applies its synced settings.
    Q_INVOKABLE void restore(const QString &repo, const QString &destination);
    Q_INVOKABLE QString defaultRestoreFolder(const QString &repo) const;
    Q_INVOKABLE QString suggestedName() const;
    // Commits and pushes what is left, waiting at most `ms` milliseconds.
    Q_INVOKABLE void finish(int ms = 12000);
    Q_INVOKABLE void openOnGitHub() const;

    // Exposed for tests.
    static QString conflictName(const QString &path, const QString &host, const QDateTime &when);
    QVariantMap exportedSettings() const;
    void importSettings(const QVariantMap &settings) const;

signals:
    void rootChanged();
    void stateChanged();
    void busyChanged();
    void accountChanged();
    void settingsChanged();
    void historyChanged();
    void reposChanged();
    // A restore finished: open `path` as the vault.
    void restored(const QString &path);
    // A message for the window's toast.
    void notify(const QString &text);

private:
    using Done = std::function<void(int code, const QString &out, const QString &err)>;
    void run(const QString &program, const QStringList &args, Done done, const QString &dir = {});
    int runBlocking(const QString &program, const QStringList &args, int ms, QString *out = nullptr) const;
    void setState(const QString &state, const QString &message = {});
    void setBusy(bool busy);
    QString settingsKey() const;
    void loadVaultSettings();
    void poll();
    void cycle(bool push);
    void commit(std::function<void(bool committed)> next);
    void pull(std::function<void(bool ok)> next);
    void resolveConflicts(std::function<void(bool ok)> next);
    void push(std::function<void(bool ok)> next);
    void prepareRepository(std::function<void(bool ok)> next);
    void ensureIdentity(std::function<void()> next);
    void loadHistory();
    void fail(const QString &err);
    bool writeSettingsFile() const;
    void excludeLargeFiles() const;
    static bool offlineError(const QString &err);

    QString m_root;
    bool m_enabled = false;
    QString m_state = QStringLiteral("off");
    QString m_message;
    QString m_remote;
    QString m_branch = QStringLiteral("main");
    QDateTime m_lastSync;
    int m_conflicts = 0;
    bool m_busy = false;
    bool m_again = false;
    bool m_againPush = false;
    bool m_paused = false;
    bool m_gh = false;
    bool m_git = false;
    QString m_account;
    QString m_deviceCode;
    int m_commitDelay = 60;
    int m_pushMinutes = 5;
    bool m_syncSettings = true;
    QVariantList m_history;
    QVariantList m_repos;
    QString m_lastStatus;
    QDateTime m_changedAt;
    QTimer m_poll;
    QTimer m_pushTimer;
    QProcess *m_login = nullptr;
};
