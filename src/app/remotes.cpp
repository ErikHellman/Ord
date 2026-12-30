// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "remotes.h"

#include "core/library.h"

#include <QDir>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>

namespace ord {
namespace {

using namespace std::chrono_literals;

SshTools& tools() {
    static SshTools all;
    return all;
}

SecretStore& secrets() {
    static SecretStore store = desktop_secrets();
    return store;
}

const char* kind_of(const SshQuestion& question) {
    return question.kind == SshQuestion::Kind::Passphrase ? "passphrase" : "password";
}

// The parts of libsecret that Ord uses, as its documentation describes them. It is LGPL, and
// loads at the first password.
struct SecretLibrary {
    struct Attribute {
        const char* name;
        int type; // 0 is a string
    };
    struct Schema {
        const char* name;
        int flags;
        std::array<Attribute, 32> attributes;
        int reserved;
        std::array<void*, 7> more;
    };
    Library library{"libsecret-1.so.0"};
    // NOLINTBEGIN(*-vararg)
    char* (*lookup)(const Schema*, void* cancellable, void** error, ...) = nullptr;
    int (*store)(const Schema*, const char* collection, const char* label, const char* password,
                 void* cancellable, void** error, ...) = nullptr;
    // NOLINTEND(*-vararg)
    void (*release)(char*) = nullptr;
    Schema schema{.name = "ord.ssh",
                  .flags = 0,
                  .attributes = {{{"kind", 0}, {"subject", 0}}},
                  .reserved = 0,
                  .more = {}};

    SecretLibrary() {
        library.find(lookup, "secret_password_lookup_sync");
        library.find(store, "secret_password_store_sync");
        library.find(release, "secret_password_free");
    }
    static SecretLibrary& instance() {
        static SecretLibrary library;
        return library;
    }
};

} // namespace

SecretStore desktop_secrets() {
    return {.find = [](const std::string& kind,
                       const std::string& subject) -> std::optional<std::string> {
                SecretLibrary& secret = SecretLibrary::instance();
                if (!secret.library) {
                    return std::nullopt;
                }
                char* const found =
                    secret.lookup(&secret.schema, nullptr, nullptr, "kind", kind.c_str(), "subject",
                                  subject.c_str(), nullptr); // NOLINT(*-vararg)
                if (found == nullptr) {
                    return std::nullopt;
                }
                std::string result(found);
                secret.release(found);
                return result;
            },
            .keep =
                [](const std::string& kind, const std::string& subject, const std::string& value) {
                    SecretLibrary& secret = SecretLibrary::instance();
                    if (secret.library) {
                        const std::string label = "Ord: ssh " + kind + " for " + subject;
                        secret.store(&secret.schema, nullptr, label.c_str(), value.c_str(), nullptr,
                                     nullptr, "kind", kind.c_str(), "subject", subject.c_str(),
                                     nullptr); // NOLINT(*-vararg)
                    }
                }};
}

// ---------------------------------------------------------------- question

void RemoteQuestion::answer(std::optional<RemoteHost::Reply> reply) {
    {
        const std::scoped_lock lock(mutex_);
        answered_ = true;
        reply_ = std::move(reply);
    }
    wake_.notify_all();
}

std::optional<RemoteHost::Reply> RemoteQuestion::wait(const std::function<bool()>& gone) {
    std::unique_lock lock(mutex_);
    while (!wake_.wait_for(lock, 100ms, [this] { return answered_; })) {
        if (gone()) {
            lock.unlock();
            Q_EMIT this->gone();
            return std::nullopt;
        }
    }
    return reply_;
}

// ---------------------------------------------------------------- hosts

Remotes::Remotes() = default;

Remotes::~Remotes() {
    for (const auto& [name, entry] : hosts_) {
        entry.host->close();
    }
}

void Remotes::setTools(SshTools all) {
    tools() = std::move(all);
}

void Remotes::setSecrets(SecretStore store) {
    secrets() = std::move(store);
}

Remotes::Entry& Remotes::entryOf(const std::string& name) {
    Entry& entry = hosts_[name];
    if (entry.host == nullptr) {
        SshTools with = tools();
        if (with.runtime.empty()) {
            std::error_code error;
            const char* const runtime = std::getenv("XDG_RUNTIME_DIR"); // NOLINT(concurrency-*)
            with.runtime = runtime != nullptr && *runtime == '/'
                               ? std::filesystem::path(runtime)
                               : std::filesystem::temp_directory_path(error);
        }
        const QString host = QString::fromStdString(name);
        entry.host = std::make_unique<RemoteHost>(
            name, std::move(with),
            RemoteHost::User{
                .ask =
                    [this, host](const SshQuestion& question, const std::function<bool()>& gone) {
                        auto asked = std::shared_ptr<RemoteQuestion>(
                            new RemoteQuestion(question, host),
                            [](RemoteQuestion* done) { done->deleteLater(); });
                        asked->moveToThread(thread());
                        QMetaObject::invokeMethod(this,
                                                  [this, asked] { Q_EMIT this->asked(asked); });
                        return asked->wait(gone);
                    },
                .find =
                    [](const SshQuestion& question) {
                        return secrets().find ? secrets().find(kind_of(question), question.subject)
                                              : std::nullopt;
                    },
                .keep =
                    [](const SshQuestion& question, const std::string& secret) {
                        if (secrets().keep) {
                            secrets().keep(kind_of(question), question.subject, secret);
                        }
                    }});
        entry.worker = std::make_unique<Worker>();
    }
    return entry;
}

bool Remotes::connected(const std::string& host) const {
    const auto found = hosts_.find(host);
    return found != hosts_.end() && found->second.host->connected();
}

void Remotes::cancel(const std::string& host) {
    if (const auto found = hosts_.find(host); found != hosts_.end()) {
        found->second.host->cancel();
    }
}

void Remotes::useSudo(const std::string& host, bool uses) {
    Entry& entry = entryOf(host);
    entry.sudo += uses ? 1 : -1;
    if (entry.sudo == 0) {
        entry.worker->run([each = entry.host.get()] { each->end_sudo(); });
    }
}

void Remotes::learnHome(const std::string& host, const std::string& wanted,
                        const std::string& real) {
    if (wanted.starts_with('~') && real.ends_with(wanted.substr(1))) {
        entryOf(host).home = real.substr(0, real.size() - wanted.size() + 1);
    }
}

std::filesystem::path Remotes::resolve(const std::filesystem::path& file) const {
    auto place = remote_place(file);
    if (!place) {
        return file;
    }
    const auto entry = hosts_.find(place->host);
    if (entry == hosts_.end() || entry->second.home.empty() || !place->path.starts_with('~')) {
        return file;
    }
    place->path = plain_remote_path(entry->second.home + place->path.substr(1));
    return place->file();
}

std::vector<std::string> Remotes::knownHosts() {
    const std::vector<std::string>& words = tools().ssh;
    const auto option = std::ranges::find(words, std::string("-F"));
    if (option != words.end() && option + 1 != words.end()) {
        return ssh_hosts(*(option + 1));
    }
    return ssh_hosts(std::filesystem::path(QDir::homePath().toStdString()) / ".ssh/config");
}

QString Remotes::explain(const RemoteError& error, const QString& host) {
    using Kind = RemoteError::Kind;
    const QString detail = QString::fromStdString(error.detail);
    const auto with_detail = [&detail](const QString& text) {
        return detail.isEmpty() ? text : text + u"\n" + detail;
    };
    switch (error.kind) {
    case Kind::Cancelled:
        return tr("You cancelled the connection to %1.").arg(host);
    case Kind::SignIn:
        return tr("%1 did not accept the sign-in.").arg(host);
    case Kind::HostKeyChanged:
        return tr("The key of %1 is not the one that this computer knows. It can be a new "
                  "installation, or another computer that pretends to be this host. Ord does not "
                  "connect. If the new key is right, remove the old one from the file known_hosts.")
            .arg(host);
    case Kind::Unreachable:
        return with_detail(tr("Ord cannot connect to %1.").arg(host));
    case Kind::NoSftp:
        return tr("%1 does not offer files through SFTP.").arg(host);
    case Kind::Lost:
        return with_detail(tr("The connection to %1 was lost.").arg(host));
    case Kind::NoSudo:
        return with_detail(tr("%1 does not permit sudo.").arg(host));
    case Kind::NoPermission:
        return tr("You have no permission for this on %1.").arg(host);
    case Kind::NotFound:
        return tr("There is no such file or folder on %1.").arg(host);
    default:
        return with_detail(tr("This did not work on %1.").arg(host));
    }
}

QString shown_path(const std::filesystem::path& path) {
    const auto place = remote_place(path);
    return QString::fromStdString(place ? place->shown() : path.string());
}

} // namespace ord
