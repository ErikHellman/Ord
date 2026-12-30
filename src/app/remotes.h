// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "worker.h"

#include "core/remote_host.h"
#include "core/remote_path.h"

#include <QCoreApplication>
#include <QObject>
#include <QPointer>
#include <QString>

#include <condition_variable>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <type_traits>

namespace ord {

// One question of ssh, which a window shows. A connection waits for the answer.
class RemoteQuestion : public QObject {
    Q_OBJECT

public:
    RemoteQuestion(SshQuestion question, QString host)
        : question_(std::move(question)), host_(std::move(host)) {}
    // The thread of the connection could still read the answer.
    ~RemoteQuestion() override { const std::scoped_lock lock(mutex_); }
    RemoteQuestion(const RemoteQuestion&) = delete;
    RemoteQuestion& operator=(const RemoteQuestion&) = delete;

    const SshQuestion& question() const { return question_; }
    const QString& host() const { return host_; }
    // Nothing: the user cancels.
    void answer(std::optional<RemoteHost::Reply> reply);

    // For the thread of the connection
    std::optional<RemoteHost::Reply> wait(const std::function<bool()>& gone);

Q_SIGNALS:
    void gone(); // Nobody waits for the answer any more.

private:
    SshQuestion question_;
    QString host_;
    std::mutex mutex_;
    std::condition_variable wake_;
    bool answered_ = false;
    std::optional<RemoteHost::Reply> reply_;
};

// The passwords that the desktop keeps. Both functions can wait, also for the user.
struct SecretStore {
    std::function<std::optional<std::string>(const std::string& kind, const std::string& subject)>
        find;
    std::function<void(const std::string& kind, const std::string& subject,
                       const std::string& secret)>
        keep;
};
// That of the Secret Service, which GNOME Keyring and KWallet offer. Loads at the first use.
SecretStore desktop_secrets();

// The hosts that Ord works with, each with a thread of its own.
class Remotes : public QObject {
    Q_OBJECT

public:
    Remotes();
    ~Remotes() override;

    // Where the programs are. Before the first use.
    static void setTools(SshTools tools);
    static void setSecrets(SecretStore secrets);

    // Runs `work(host)` there, and then `then(result)` here if the owner still exists.
    template <typename Work, typename Then>
    void run(QObject* owner, const std::string& name, Work work, Then then) {
        Entry& entry = entryOf(name);
        entry.worker->run([owner = QPointer<QObject>(owner), host = entry.host.get(),
                           work = std::move(work), then = std::move(then), this] mutable {
            auto result = std::make_shared<std::invoke_result_t<Work, RemoteHost&>>(work(*host));
            QMetaObject::invokeMethod(this, [owner, result, then = std::move(then)] mutable {
                if (owner != nullptr) {
                    then(*result);
                }
            });
        });
    }
    bool connected(const std::string& host) const;
    // Ends what runs, and the connection.
    void cancel(const std::string& host);
    // Each document that uses sudo there says so. After the last one, sudo ends.
    void useSudo(const std::string& host, bool uses);
    // The home folder is known after the first path that begins with it.
    void learnHome(const std::string& host, const std::string& wanted, const std::string& real);
    // The same file with an absolute path, if that is known
    std::filesystem::path resolve(const std::filesystem::path& file) const;
    // The names in the configuration of ssh
    static std::vector<std::string> knownHosts();

    // For the user
    static QString explain(const RemoteError& error, const QString& host);

Q_SIGNALS:
    // The front window shows it.
    void asked(const std::shared_ptr<ord::RemoteQuestion>& question);

private:
    struct Entry {
        std::unique_ptr<RemoteHost> host;
        int sudo = 0;                   // documents that use it
        std::string home;               // or empty, if it is not known
        std::unique_ptr<Worker> worker; // goes first, because its tasks use the host
    };
    Entry& entryOf(const std::string& name);

    std::map<std::string, Entry> hosts_;
};

// A path as people write it: "host:/etc/hosts" for a file on a host
QString shown_path(const std::filesystem::path& path);

} // namespace ord
