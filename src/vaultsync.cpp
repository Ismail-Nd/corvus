#include "vaultsync.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QSysInfo>
#include <QUrl>

namespace {
constexpr qint64 largeFile = 95LL * 1024 * 1024; // GitHub refuses files over 100 MB
const QString settingsFile = QStringLiteral(".corvus/settings.json");
const QString vaultTopic = QStringLiteral("corvus-vault");

const QString gitignore = QStringLiteral(
    "# Corvus Sync\n"
    ".corvus/cache/\n"
    ".trash/\n"
    ".DS_Store\n"
    "Thumbs.db\n"
    "*.swp\n"
    "*~\n"
    ".~lock.*\n");

// Settings that follow the writer from computer to computer. Window places,
// recent files and anything keyed by a path stay on each computer.
bool portableKey(const QString &key) {
    static const QStringList prefixes{
        QStringLiteral("editor/"), QStringLiteral("text/"), QStringLiteral("ui/appearance"),
        QStringLiteral("ui/prefs/"), QStringLiteral("ui/shortcuts"), QStringLiteral("ui/graphSettings"),
        QStringLiteral("ui/graphLocalSettings"), QStringLiteral("ui/typewriterMode"),
        QStringLiteral("ui/focusDimming"), QStringLiteral("ui/viewMode"), QStringLiteral("ui/descending"),
        QStringLiteral("ui/searchSort"), QStringLiteral("ui/keys"), QStringLiteral("sync/commitDelay"),
        QStringLiteral("sync/pushMinutes")};
    return std::any_of(prefixes.begin(), prefixes.end(), [&](const QString &p) { return key.startsWith(p); });
}

QString hostName() {
    QString host = QSysInfo::machineHostName();
    return host.isEmpty() ? QStringLiteral("another computer") : host;
}
}

VaultSync::VaultSync(QObject *parent) : QObject(parent) {
    QSettings settings;
    m_commitDelay = qBound(10, settings.value("sync/commitDelay", 60).toInt(), 3600);
    m_pushMinutes = qBound(1, settings.value("sync/pushMinutes", 5).toInt(), 240);
    m_syncSettings = settings.value("sync/settings", true).toBool();
    m_poll.setInterval(10000);
    connect(&m_poll, &QTimer::timeout, this, &VaultSync::poll);
    m_pushTimer.setInterval(m_pushMinutes * 60000);
    connect(&m_pushTimer, &QTimer::timeout, this, [this] { cycle(true); });
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] { finish(); });
    m_git = !QStandardPaths::findExecutable("git").isEmpty();
    m_gh = !QStandardPaths::findExecutable("gh").isEmpty();
}

VaultSync::~VaultSync() {
    for (auto *process : findChildren<QProcess *>()) {
        process->disconnect();
        process->kill();
        process->waitForFinished(300);
    }
}

QString VaultSync::settingsKey() const {
    return "sync/vaults/" + QString::fromLatin1(QCryptographicHash::hash(QDir(m_root).canonicalPath().toUtf8(),
                                                                         QCryptographicHash::Sha256).toHex().left(32)) + "/";
}

bool VaultSync::repository() const {
    return !m_root.isEmpty() && QFileInfo(QDir(m_root).filePath(".git")).isDir();
}

void VaultSync::setRoot(const QString &root) {
    if (root == m_root) return;
    if (m_enabled && !m_root.isEmpty()) finish(6000);
    m_root = root;
    m_lastStatus.clear();
    m_changedAt = {};
    m_conflicts = 0;
    loadVaultSettings();
    emit rootChanged();
}

void VaultSync::loadVaultSettings() {
    QSettings settings;
    m_enabled = !m_root.isEmpty() && settings.value(settingsKey() + "enabled", false).toBool() && repository();
    m_lastSync = settings.value(settingsKey() + "lastSync").toDateTime();
    m_remote.clear();
    m_history.clear();
    emit historyChanged();
    m_poll.stop();
    m_pushTimer.stop();
    if (!m_enabled) {
        setState(QStringLiteral("off"));
        return;
    }
    setState(QStringLiteral("idle"));
    run("git", {"remote", "get-url", "origin"}, [this](int code, const QString &out, const QString &) {
        if (code == 0) { m_remote = out.trimmed(); emit stateChanged(); }
    });
    run("git", {"symbolic-ref", "--short", "HEAD"}, [this](int code, const QString &out, const QString &) {
        if (code == 0 && !out.trimmed().isEmpty()) m_branch = out.trimmed();
    });
    loadHistory();
    m_poll.start();
    m_pushTimer.start();
    // What other computers wrote since this one last looked.
    QTimer::singleShot(1500, this, [this] { cycle(true); });
}

void VaultSync::setCommitDelay(int seconds) {
    seconds = qBound(10, seconds, 3600);
    if (seconds == m_commitDelay) return;
    m_commitDelay = seconds;
    QSettings().setValue("sync/commitDelay", seconds);
    emit settingsChanged();
}

void VaultSync::setPushMinutes(int minutes) {
    minutes = qBound(1, minutes, 240);
    if (minutes == m_pushMinutes) return;
    m_pushMinutes = minutes;
    m_pushTimer.setInterval(minutes * 60000);
    QSettings().setValue("sync/pushMinutes", minutes);
    emit settingsChanged();
}

void VaultSync::setSyncSettings(bool on) {
    if (on == m_syncSettings) return;
    m_syncSettings = on;
    QSettings().setValue("sync/settings", on);
    emit settingsChanged();
}

void VaultSync::setState(const QString &state, const QString &message) {
    if (state == m_state && message == m_message) return;
    m_state = state;
    m_message = message;
    emit stateChanged();
}

void VaultSync::setBusy(bool busy) {
    if (busy == m_busy) return;
    m_busy = busy;
    emit busyChanged();
}

void VaultSync::run(const QString &program, const QStringList &args, Done done, const QString &dir) {
    auto *process = new QProcess(this);
    process->setWorkingDirectory(dir.isEmpty() ? m_root : dir);
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("GIT_TERMINAL_PROMPT", "0");
    env.insert("GH_PROMPT_DISABLED", "1");
    env.insert("GIT_EDITOR", "true");
    env.insert("LC_ALL", "C");
    process->setProcessEnvironment(env);
    connect(process, &QProcess::finished, this, [process, done](int code, QProcess::ExitStatus status) {
        const QString out = QString::fromUtf8(process->readAllStandardOutput());
        const QString err = QString::fromUtf8(process->readAllStandardError());
        process->deleteLater();
        if (done) done(status == QProcess::NormalExit ? code : -1, out, err);
    });
    connect(process, &QProcess::errorOccurred, this, [process, done](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) return;
        process->deleteLater();
        if (done) done(-1, {}, QStringLiteral("could not start ") + process->program());
    });
    process->start(program, args);
}

int VaultSync::runBlocking(const QString &program, const QStringList &args, int ms, QString *out) const {
    QProcess process;
    process.setWorkingDirectory(m_root);
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("GIT_TERMINAL_PROMPT", "0");
    env.insert("GIT_EDITOR", "true");
    process.setProcessEnvironment(env);
    process.start(program, args);
    if (!process.waitForFinished(qMax(100, ms))) {
        process.kill();
        process.waitForFinished(500);
        return -1;
    }
    if (out) *out = QString::fromUtf8(process.readAllStandardOutput());
    return process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -1;
}

bool VaultSync::offlineError(const QString &err) {
    static const QRegularExpression offline(QStringLiteral(
        "Could not resolve host|unable to access|Connection timed out|Network is unreachable|"
        "Failed to connect|Temporary failure in name resolution|Could not read from remote"),
        QRegularExpression::CaseInsensitiveOption);
    return offline.match(err).hasMatch();
}

void VaultSync::fail(const QString &err) {
    setBusy(false);
    m_again = false;
    if (offlineError(err)) {
        setState(QStringLiteral("offline"), tr("Offline. Changes are kept and sent when you're back online."));
        return;
    }
    QString line = err.trimmed().section('\n', -1).trimmed();
    if (line.startsWith("fatal: ")) line = line.mid(7);
    if (line.startsWith("error: ")) line = line.mid(7);
    setState(QStringLiteral("error"), line.isEmpty() ? tr("Sync stopped with an error.") : line);
}

void VaultSync::refreshAccount() {
    m_git = !QStandardPaths::findExecutable("git").isEmpty();
    m_gh = !QStandardPaths::findExecutable("gh").isEmpty();
    emit accountChanged();
    if (!m_gh) return;
    run("gh", {"api", "user", "--jq", ".login"}, [this](int code, const QString &out, const QString &) {
        const QString login = code == 0 ? out.trimmed() : QString();
        if (login == m_account) return;
        m_account = login;
        emit accountChanged();
    }, QDir::homePath());
}

void VaultSync::signIn() {
    if (!m_gh) {
        emit notify(tr("Install the GitHub CLI (gh) to sign in."));
        return;
    }
    if (m_login) return;
    m_login = new QProcess(this);
    m_login->setWorkingDirectory(QDir::homePath());
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("GH_NO_UPDATE_NOTIFIER", "1");
    env.insert("BROWSER", "true"); // Corvus opens the page itself
    m_login->setProcessEnvironment(env);
    m_login->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_login, &QProcess::readyRead, this, [this] {
        const QString text = QString::fromUtf8(m_login->readAll());
        static const QRegularExpression codeRe(QStringLiteral("code: ([A-Z0-9]{4}-[A-Z0-9]{4})"));
        if (const auto match = codeRe.match(text); match.hasMatch()) {
            m_deviceCode = match.captured(1);
            emit accountChanged();
            QDesktopServices::openUrl(QUrl(QStringLiteral("https://github.com/login/device")));
        }
        if (text.contains("Press Enter")) m_login->write("\n");
    });
    connect(m_login, &QProcess::finished, this, [this](int code) {
        m_login->deleteLater();
        m_login = nullptr;
        m_deviceCode.clear();
        emit accountChanged();
        if (code == 0) {
            // Lets plain git push and pull with the same sign-in.
            run("gh", {"auth", "setup-git"}, [this](int, const QString &, const QString &) { refreshAccount(); }, QDir::homePath());
            emit notify(tr("Signed in to GitHub."));
        } else {
            emit notify(tr("GitHub sign-in did not finish."));
        }
    });
    m_login->start("gh", {"auth", "login", "--hostname", "github.com", "--git-protocol", "https", "--web", "--skip-ssh-key",
                          "--scopes", "repo"});
}

QString VaultSync::suggestedName() const {
    QString name = QFileInfo(m_root).fileName().toLower();
    name.replace(QRegularExpression(QStringLiteral("[^a-z0-9._-]+")), QStringLiteral("-"));
    name.remove(QRegularExpression(QStringLiteral("^-+|-+$")));
    return name.isEmpty() ? QStringLiteral("notes") : name + QStringLiteral("-vault");
}

void VaultSync::ensureIdentity(std::function<void()> next) {
    run("git", {"config", "user.email"}, [this, next](int code, const QString &out, const QString &) {
        if (code == 0 && !out.trimmed().isEmpty()) { next(); return; }
        // Commits need a name; borrow the GitHub account's private address.
        const QString who = m_account.isEmpty() ? QStringLiteral("Corvus") : m_account;
        const QString mail = m_account.isEmpty() ? QStringLiteral("corvus@localhost")
                                                 : m_account + QStringLiteral("@users.noreply.github.com");
        run("git", {"config", "user.name", who}, [this, mail, next](int, const QString &, const QString &) {
            run("git", {"config", "user.email", mail}, [next](int, const QString &, const QString &) { next(); });
        });
    });
}

void VaultSync::prepareRepository(std::function<void(bool ok)> next) {
    if (m_root.isEmpty() || !QFileInfo(m_root).isDir()) {
        fail(tr("Open a vault first."));
        next(false);
        return;
    }
    QFile ignore(QDir(m_root).filePath(".gitignore"));
    if (!ignore.exists() && ignore.open(QIODevice::WriteOnly)) {
        ignore.write(gitignore.toUtf8());
        ignore.close();
    }
    const auto identity = [this, next] { ensureIdentity([next] { next(true); }); };
    if (repository()) { identity(); return; }
    run("git", {"init", "-b", "main"}, [this, identity, next](int code, const QString &, const QString &err) {
        if (code != 0) { fail(err); next(false); return; }
        m_branch = QStringLiteral("main");
        identity();
    });
}

void VaultSync::connectNew(const QString &requested, bool isPrivate) {
    if (m_busy) return;
    const QString name = requested.trimmed().isEmpty() ? suggestedName() : requested.trimmed();
    setBusy(true);
    setState(QStringLiteral("syncing"), tr("Creating your GitHub repository…"));
    prepareRepository([this, name, isPrivate](bool ok) {
        if (!ok) return;
        writeSettingsFile();
        excludeLargeFiles();
        run("git", {"add", "-A"}, [this, name, isPrivate](int, const QString &, const QString &) {
            run("git", {"commit", "-m", "Corvus vault", "--allow-empty"}, [this, name, isPrivate](int, const QString &, const QString &) {
                QStringList args{"repo", "create", name, isPrivate ? "--private" : "--public", "--source", ".",
                                 "--remote", "origin", "--push", "--description", tr("Notes synced by Corvus")};
                run("gh", args, [this](int code, const QString &, const QString &err) {
                    if (code != 0) { fail(err); return; }
                    run("gh", {"repo", "edit", "--add-topic", vaultTopic}, nullptr);
                    QSettings().setValue(settingsKey() + "enabled", true);
                    setBusy(false);
                    m_lastSync = QDateTime::currentDateTime();
                    QSettings().setValue(settingsKey() + "lastSync", m_lastSync);
                    loadVaultSettings();
                    emit notify(tr("Your vault is backed up to GitHub."));
                });
            });
        });
    });
}

void VaultSync::connectExisting(const QString &given) {
    if (m_busy) return;
    QString remote = given.trimmed();
    static const QRegularExpression shortName(QStringLiteral("^[\\w.-]+/[\\w.-]+$"));
    if (shortName.match(remote).hasMatch()) remote = QStringLiteral("https://github.com/") + remote + QStringLiteral(".git");
    if (remote.isEmpty()) return;
    setBusy(true);
    setState(QStringLiteral("syncing"), tr("Connecting to %1…").arg(remote));
    prepareRepository([this, remote](bool ok) {
        if (!ok) return;
        run("git", {"remote", "remove", "origin"}, [this, remote](int, const QString &, const QString &) {
            run("git", {"remote", "add", "origin", remote}, [this](int code, const QString &, const QString &err) {
                if (code != 0) { fail(err); return; }
                QSettings().setValue(settingsKey() + "enabled", true);
                setBusy(false);
                loadVaultSettings();
            });
        });
    });
}

void VaultSync::disconnectVault() {
    QSettings().setValue(settingsKey() + "enabled", false);
    loadVaultSettings();
    emit notify(tr("Sync is off for this vault. The copy on GitHub stays."));
}

void VaultSync::pause() { m_paused = true; setState(QStringLiteral("idle"), tr("Paused")); }
void VaultSync::resume() { m_paused = false; setState(QStringLiteral("idle")); cycle(true); }

void VaultSync::noteSaved() {
    if (!m_enabled) return;
    m_changedAt = QDateTime::currentDateTime();
    if (m_state == QStringLiteral("idle")) setState(QStringLiteral("pending"), tr("Changes waiting to be backed up"));
}

void VaultSync::syncNow() {
    if (!m_enabled) return;
    m_changedAt = {};
    cycle(true);
}

void VaultSync::poll() {
    if (!m_enabled || m_busy || m_paused) return;
    run("git", {"status", "--porcelain", "-uall"}, [this](int code, const QString &out, const QString &) {
        if (code != 0) return;
        const QDateTime now = QDateTime::currentDateTime();
        if (out.isEmpty()) {
            m_lastStatus.clear();
            if (m_state == QStringLiteral("pending")) setState(QStringLiteral("idle"));
            return;
        }
        if (out != m_lastStatus) {
            m_lastStatus = out;
            m_changedAt = now;
            setState(QStringLiteral("pending"), tr("Changes waiting to be backed up"));
            return;
        }
        // Writing has paused long enough: commit, and push straight away.
        if (m_changedAt.isValid() && m_changedAt.secsTo(now) >= m_commitDelay) cycle(true);
    });
}

bool VaultSync::writeSettingsFile() const {
    if (!m_syncSettings || m_root.isEmpty()) return false;
    const QJsonObject object = QJsonObject::fromVariantMap(exportedSettings());
    const QByteArray bytes = QJsonDocument(object).toJson(QJsonDocument::Indented);
    QDir(m_root).mkpath(".corvus");
    QFile file(QDir(m_root).filePath(settingsFile));
    if (file.open(QIODevice::ReadOnly) && file.readAll() == bytes) return false;
    file.close();
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    return file.write(bytes) == bytes.size();
}

QVariantMap VaultSync::exportedSettings() const {
    QSettings settings;
    QVariantMap values;
    for (const QString &key : settings.allKeys())
        if (portableKey(key)) values.insert(key, settings.value(key));
    return values;
}

void VaultSync::importSettings(const QVariantMap &values) const {
    QSettings settings;
    for (auto it = values.cbegin(); it != values.cend(); ++it)
        if (portableKey(it.key())) settings.setValue(it.key(), it.value());
}

void VaultSync::excludeLargeFiles() const {
    if (!repository()) return;
    QStringList large;
    QDirIterator it(m_root, QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
    const QDir root(m_root);
    while (it.hasNext()) {
        const QString path = it.next();
        const QString relative = root.relativeFilePath(path);
        if (relative.startsWith(".git/")) continue;
        if (it.fileInfo().size() > largeFile) large << "/" + relative;
    }
    if (large.isEmpty()) return;
    QFile exclude(root.filePath(".git/info/exclude"));
    QString existing;
    if (exclude.open(QIODevice::ReadOnly)) existing = QString::fromUtf8(exclude.readAll());
    exclude.close();
    QStringList added;
    for (const QString &line : large)
        if (!existing.split('\n').contains(line)) added << line;
    if (added.isEmpty() || !exclude.open(QIODevice::Append)) return;
    exclude.write(("# Over GitHub's file size limit (Corvus Sync)\n" + added.join('\n') + "\n").toUtf8());
}

void VaultSync::commit(std::function<void(bool committed)> next) {
    writeSettingsFile();
    excludeLargeFiles();
    run("git", {"add", "-A"}, [this, next](int code, const QString &, const QString &err) {
        if (code != 0) { fail(err); return; }
        run("git", {"diff", "--cached", "--name-only"}, [this, next](int, const QString &out, const QString &) {
            const QStringList files = out.split('\n', Qt::SkipEmptyParts);
            if (files.isEmpty()) { next(false); return; }
            const int notes = int(std::count_if(files.begin(), files.end(), [](const QString &f) {
                return f.endsWith(".md", Qt::CaseInsensitive) || f.endsWith(".markdown", Qt::CaseInsensitive);
            }));
            QString summary = notes == 1 && files.size() == 1 ? QFileInfo(files.first()).completeBaseName()
                : notes > 0 ? tr("%n note(s)", "", notes) : tr("%n file(s)", "", int(files.size()));
            const QString subject = QStringLiteral("%1 · %2 · %3")
                .arg(summary, QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm"), hostName());
            run("git", {"commit", "-q", "-m", subject, "-m", files.mid(0, 50).join('\n')},
                [this, next](int code, const QString &, const QString &err) {
                    if (code != 0) { fail(err); return; }
                    m_lastStatus.clear();
                    m_changedAt = {};
                    next(true);
                });
        });
    });
}

QString VaultSync::conflictName(const QString &path, const QString &host, const QDateTime &when) {
    const QFileInfo info(path);
    const QString dir = info.path() == "." ? QString() : info.path() + "/";
    const QString suffix = info.suffix().isEmpty() ? QString() : "." + info.suffix();
    QString who = host;
    who.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|]")), "-");
    return dir + info.completeBaseName() + " (conflict " + who + " " + when.toString("yyyy-MM-dd HHmm") + ")" + suffix;
}

void VaultSync::resolveConflicts(std::function<void(bool ok)> next) {
    run("git", {"diff", "--name-only", "--diff-filter=U"}, [this, next](int, const QString &out, const QString &) {
        const QStringList files = out.split('\n', Qt::SkipEmptyParts);
        if (files.isEmpty()) { next(true); return; }
        // Keep both: this computer's note stays put, the other's goes beside it.
        const QDateTime when = QDateTime::currentDateTime();
        for (const QString &file : files) {
            QString theirs;
            QProcess show;
            show.setWorkingDirectory(m_root);
            show.start("git", {"show", ":3:" + file});
            show.waitForFinished(10000);
            const QByteArray bytes = show.readAllStandardOutput();
            if (show.exitCode() == 0) {
                const QString copy = conflictName(file, tr("from other computer"), when);
                QFile out(QDir(m_root).filePath(copy));
                if (out.open(QIODevice::WriteOnly)) out.write(bytes);
            }
            QProcess ours;
            ours.setWorkingDirectory(m_root);
            ours.start("git", {"checkout", "--ours", "--", file});
            ours.waitForFinished(10000);
            if (ours.exitCode() != 0) { // deleted here, changed there: keep theirs in place
                QProcess keep;
                keep.setWorkingDirectory(m_root);
                keep.start("git", {"checkout", "--theirs", "--", file});
                keep.waitForFinished(10000);
            }
        }
        m_conflicts += int(files.size());
        run("git", {"add", "-A"}, [this, next, files](int, const QString &, const QString &) {
            run("git", {"commit", "-q", "--no-edit", "-m", tr("Merge, keeping both versions of %n note(s)", "", int(files.size()))},
                [this, next, files](int code, const QString &, const QString &err) {
                    if (code != 0) { fail(err); next(false); return; }
                    emit notify(tr("%n note(s) changed on two computers. Both versions are kept.", "", int(files.size())));
                    next(true);
                });
        });
    });
}

void VaultSync::pull(std::function<void(bool ok)> next) {
    run("git", {"fetch", "-q", "origin"}, [this, next](int code, const QString &, const QString &err) {
        if (code != 0) { fail(err); next(false); return; }
        const QString upstream = "origin/" + m_branch;
        run("git", {"rev-parse", "--verify", "-q", upstream}, [this, next, upstream](int code, const QString &, const QString &) {
            if (code != 0) { next(true); return; } // nothing pushed yet
            run("git", {"merge", "--no-edit", "-q", "--allow-unrelated-histories", upstream},
                [this, next](int code, const QString &out, const QString &err) {
                    if (code == 0) { next(true); return; }
                    if ((out + err).contains("CONFLICT")) { resolveConflicts(next); return; }
                    fail(err);
                    next(false);
                });
        });
    });
}

void VaultSync::push(std::function<void(bool ok)> next) {
    run("git", {"push", "-q", "-u", "origin", "HEAD:" + m_branch}, [this, next](int code, const QString &, const QString &err) {
        if (code != 0) { fail(err); next(false); return; }
        next(true);
    });
}

void VaultSync::cycle(bool withPush) {
    if (!m_enabled || m_paused) return;
    if (m_busy) { m_again = true; m_againPush = m_againPush || withPush; return; }
    setBusy(true);
    setState(QStringLiteral("syncing"), tr("Syncing…"));
    commit([this, withPush](bool committed) {
        const auto done = [this](bool ok) {
            if (!ok) return;
            setBusy(false);
            m_lastSync = QDateTime::currentDateTime();
            QSettings().setValue(settingsKey() + "lastSync", m_lastSync);
            setState(QStringLiteral("idle"), m_conflicts ? tr("%n note(s) kept in two versions", "", m_conflicts) : QString());
            loadHistory();
            if (m_again) {
                const bool again = m_againPush;
                m_again = m_againPush = false;
                cycle(again);
            }
        };
        Q_UNUSED(committed);
        if (!withPush) { done(true); return; }
        pull([this, done](bool ok) {
            if (!ok) return;
            push(done);
        });
    });
}

void VaultSync::loadHistory() {
    if (!repository()) return;
    run("git", {"log", "-n", "30", "--format=%H%x09%ct%x09%s"}, [this](int code, const QString &out, const QString &) {
        if (code != 0) return;
        QVariantList rows;
        for (const QString &line : out.split('\n', Qt::SkipEmptyParts)) {
            const QStringList parts = line.split('\t');
            if (parts.size() < 3) continue;
            rows.append(QVariantMap{{"commit", parts[0]},
                                    {"when", QDateTime::fromSecsSinceEpoch(parts[1].toLongLong())},
                                    {"subject", parts.mid(2).join('\t')}});
        }
        m_history = rows;
        emit historyChanged();
    });
}

void VaultSync::finish(int ms) {
    if (!m_enabled || m_root.isEmpty() || !repository() || m_paused) return;
    QElapsedTimer clock;
    clock.start();
    const auto left = [&] { return int(qMax<qint64>(200, ms - clock.elapsed())); };
    writeSettingsFile();
    excludeLargeFiles();
    if (runBlocking("git", {"add", "-A"}, left()) != 0) return;
    QString staged;
    runBlocking("git", {"diff", "--cached", "--name-only"}, left(), &staged);
    if (!staged.trimmed().isEmpty())
        runBlocking("git", {"commit", "-q", "-m", QStringLiteral("Closing Corvus · %1 · %2")
                                                    .arg(QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm"), hostName())}, left());
    QString ahead;
    if (runBlocking("git", {"rev-list", "--count", "@{u}..HEAD"}, left(), &ahead) != 0 || ahead.trimmed() != "0")
        runBlocking("git", {"push", "-q", "-u", "origin", "HEAD:" + m_branch}, left());
}

void VaultSync::openOnGitHub() const {
    QString url = m_remote;
    if (url.startsWith("git@github.com:")) url = "https://github.com/" + url.mid(15);
    if (url.endsWith(".git")) url.chop(4);
    if (url.startsWith("http")) QDesktopServices::openUrl(QUrl(url));
}

void VaultSync::listRepos() {
    if (!m_gh) return;
    run("gh", {"repo", "list", "--limit", "200", "--json", "nameWithOwner,description,isPrivate,updatedAt,repositoryTopics"},
        [this](int code, const QString &out, const QString &err) {
            if (code != 0) { emit notify(err.trimmed().section('\n', -1)); return; }
            QVariantList vaults, others;
            for (const auto &value : QJsonDocument::fromJson(out.toUtf8()).array()) {
                const QJsonObject repo = value.toObject();
                bool corvus = false;
                for (const auto &topic : repo.value("repositoryTopics").toArray())
                    corvus = corvus || topic.toObject().value("name").toString() == vaultTopic;
                const QVariantMap row{{"name", repo.value("nameWithOwner").toString()},
                                      {"description", repo.value("description").toString()},
                                      {"private", repo.value("isPrivate").toBool()},
                                      {"updated", QDateTime::fromString(repo.value("updatedAt").toString(), Qt::ISODate)},
                                      {"vault", corvus}};
                (corvus ? vaults : others).append(row);
            }
            m_repos = vaults + others;
            emit reposChanged();
        }, QDir::homePath());
}

QString VaultSync::defaultRestoreFolder(const QString &repo) const {
    const QString name = repo.section('/', -1);
    const QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    QString path = QDir(docs.isEmpty() ? QDir::homePath() : docs).filePath(name);
    for (int n = 2; QFileInfo::exists(path) && !QDir(path).isEmpty(); ++n)
        path = QDir(docs).filePath(QStringLiteral("%1 %2").arg(name).arg(n));
    return path;
}

void VaultSync::restore(const QString &repo, const QString &destination) {
    if (m_busy || repo.isEmpty() || destination.isEmpty()) return;
    if (QFileInfo::exists(destination) && !QDir(destination).isEmpty()) {
        emit notify(tr("Choose an empty folder to restore into."));
        return;
    }
    QDir().mkpath(QFileInfo(destination).absolutePath());
    setBusy(true);
    setState(QStringLiteral("syncing"), tr("Downloading %1…").arg(repo));
    const bool shortName = !repo.contains(':') && !repo.startsWith('/');
    const QString program = shortName && m_gh ? QStringLiteral("gh") : QStringLiteral("git");
    const QStringList args = program == "gh" ? QStringList{"repo", "clone", repo, destination}
                                             : QStringList{"clone", repo, destination};
    run(program, args, [this, destination](int code, const QString &, const QString &err) {
        setBusy(false);
        if (code != 0) { fail(err); return; }
        QFile file(QDir(destination).filePath(settingsFile));
        if (file.open(QIODevice::ReadOnly))
            importSettings(QJsonDocument::fromJson(file.readAll()).object().toVariantMap());
        const QString previous = m_root;
        m_root = destination;
        QSettings().setValue(settingsKey() + "enabled", true);
        m_root = previous;
        setState(m_enabled ? QStringLiteral("idle") : QStringLiteral("off"));
        emit notify(tr("Vault restored."));
        emit restored(destination);
    }, QDir::homePath());
}
