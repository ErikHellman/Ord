// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
// Files on other computers: the questions of ssh, and the panel that finds a file there.
#include "large_file.h"
#include "remotes.h"
#include "settings.h"
#include "storage.h"
#include "workspace.h"

#include <QFileInfo>
#include <QUrl>

#include <algorithm>
#include <chrono>

namespace ord {

using namespace Qt::StringLiterals;
using namespace std::chrono_literals;

namespace {

constexpr auto quiet_wait = 300ms; // A fast host shows no message.
constexpr qsizetype most_recent = 8;

RemotePlace inside(const RemotePlace& folder, const std::string& name) {
    return {.host = folder.host,
            .path = plain_remote_path(folder.path + (folder.path == "/" ? "" : "/") + name)};
}

} // namespace

// ---------------------------------------------------------------- questions of ssh

void Workspace::askRemote(const std::shared_ptr<RemoteQuestion>& remote) {
    using Kind = SshQuestion::Kind;
    const SshQuestion& asked = remote->question();
    const QString host = remote->host();
    const QString subject = QString::fromStdString(asked.subject);
    const QString words = QString::fromStdString(asked.text);
    Question question{.title = {},
                      .text = words,
                      .buttons = {tr("Connect"), tr("Cancel")},
                      .input = true,
                      .value = {},
                      .then = {},
                      .symbol = u"key"_s,
                      .secret = true,
                      .remember = asked.can_keep(),
                      .remote = remote};
    switch (asked.kind) {
    case Kind::NewHost:
        question.title = tr("Is this really “%1”?").arg(host);
        question.text = tr("This computer has not connected to it before. Compare this %1 "
                           "fingerprint with the one that you know from the host.")
                            .arg(QString::fromStdString(asked.key_type));
        question.input = false;
        question.symbol = u"network"_s;
        question.box = QString::fromStdString(asked.fingerprint);
        question.careful = true;
        break;
    case Kind::Password:
        question.title = tr("Password for %1").arg(subject.isEmpty() ? host : subject);
        question.text = tr("The host asks for it to let you in.");
        break;
    case Kind::Passphrase:
        question.title = tr("The key for “%1” is locked").arg(host);
        question.text = tr("Type the passphrase of %1.").arg(subject);
        break;
    case Kind::Code:
        question.title = tr("“%1” asks for something").arg(host);
        break;
    case Kind::Confirm:
        question.title = tr("“%1” needs an answer").arg(host);
        question.buttons = {tr("Yes"), tr("No")};
        question.input = false;
        question.careful = true;
        break;
    case Kind::Notice:
        question.title = tr("“%1” waits for you").arg(host);
        question.buttons = {tr("Cancel")};
        question.input = false;
        break;
    case Kind::Sudo:
        question.title = tr("Password for sudo on “%1”").arg(host);
        question.text = tr("Ord does not keep it.");
        question.symbol = u"lock"_s;
        question.buttons = {tr("Continue"), tr("Cancel")};
        break;
    }
    question.then = [this, remote](int button, const QString& input) {
        const bool cancels = button != 0 || remote->question().kind == SshQuestion::Kind::Notice;
        if (cancels) {
            remote->answer(std::nullopt);
            return;
        }
        const bool field = remote->question().kind != SshQuestion::Kind::NewHost &&
                           remote->question().kind != SshQuestion::Kind::Confirm;
        remote->answer(RemoteHost::Reply{.text = field ? input.toStdString() : "yes",
                                         .keep = field && remember_});
    };
    connect(remote.get(), &RemoteQuestion::gone, this,
            [this, gone = remote.get()] { withdraw(gone); });
    ask(std::move(question));
}

// Nobody waits for the answer any more.
void Workspace::withdraw(const RemoteQuestion* remote) {
    const auto found = std::ranges::find_if(
        questions_, [&](const Question& each) { return each.remote.get() == remote; });
    if (found == questions_.end()) {
        return;
    }
    const bool shows = found == questions_.begin();
    questions_.erase(found);
    if (shows) {
        Q_EMIT questionChanged();
    }
}

// ---------------------------------------------------------------- files

// The path of a file on a host turned out to be a folder.
void Workspace::openAsFolder(Document* document) {
    // A copy, because the document goes away.
    // NOLINTNEXTLINE(performance-unnecessary-copy-initialization)
    const std::filesystem::path folder = document->file();
    if (count() == 1) {
        newTab(); // the window stays
    }
    remove(indexOf(document));
    services_.settings.forgetRecentFile(QString::fromStdString(folder.string()));
    Q_EMIT folderWanted(folder);
}

bool Workspace::followRemoteLink(const Document& document, const QString& target) {
    const auto from = remote_place(document.file());
    const QUrl link(target);
    if (!from || !link.scheme().isEmpty() || target.startsWith("//"_L1)) {
        return false;
    }
    const std::string path = link.path(QUrl::FullyDecoded).toStdString();
    if (!path.empty()) {
        const std::string folder = std::filesystem::path(from->path).parent_path().string();
        openFile((path.starts_with('/')
                      ? RemotePlace{.host = from->host, .path = plain_remote_path(path)}
                      : inside({.host = from->host, .path = folder}, path))
                     .file());
    }
    return true;
}

void Workspace::toggleFollowing() {
    Document* document = this->document();
    if (document == nullptr || !document->loaded() || document->file().empty() ||
        (document->viewer() != nullptr && !document->follows())) {
        return;
    }
    const auto toggle = [document = QPointer(document)] {
        if (document != nullptr) {
            document->setFollows(!document->follows());
        }
    };
    if (!document->modified()) {
        toggle();
        return;
    }
    ask({.title = tr("Save “%1” first?").arg(document->name()),
         .text = tr("A file that Ord follows is read-only, so your changes must be in the file."),
         .buttons = {tr("Save"), tr("Cancel")},
         .then = [this, document = QPointer(document), toggle](int button, const QString&) {
             if (button == 0 && document != nullptr) {
                 saveDocument(document, [toggle](bool saved) {
                     if (saved) {
                         toggle();
                     }
                 });
             }
         }});
}

// ---------------------------------------------------------------- panel

std::vector<Picker::Entry> Workspace::remoteEntries() {
    std::vector<Picker::Entry> entries;
    for (const QString& path : services_.settings.recentFiles()) {
        if (const auto place = remote_place(path.toStdString());
            place && std::ssize(entries) < most_recent) {
            const bool is_folder = path.endsWith(u'/');
            const QString name =
                QString::fromStdString(std::filesystem::path(place->path).filename().string());
            entries.push_back({.title = name + (is_folder ? u"/"_s : u""_s),
                               .detail = QString::fromStdString(place->shown()),
                               .document = true,
                               .run = [this, path] { openRecent(path); }});
        }
    }
    for (const std::string& host : Remotes::knownHosts()) {
        entries.push_back({.title = QString::fromStdString(host),
                           .detail = tr("Host"),
                           .run = [this, host] { browse({.host = host, .path = "~"}); },
                           .stays = true});
    }
    return entries;
}

void Workspace::prepareRemotePicker() {
    picker_->typed = [this](const QString& text) -> std::optional<Picker::Entry> {
        const auto place = parse_remote(text.trimmed().toStdString());
        if (!place) {
            return std::nullopt;
        }
        return Picker::Entry{.title = tr("Open %1").arg(QString::fromStdString(place->shown())),
                             .run = [this, file = place->file()] { openFile(file); }};
    };
    connect(picker_.get(), &Picker::closed, this, [this] {
        // Without the panel, nobody waits for a new connection.
        if (!browsed_.empty() && !services_.storage.remotes().connected(browsed_)) {
            services_.storage.remotes().cancel(browsed_);
        }
        browsed_.clear();
    });
    if (remoteEntries().empty()) {
        picker_->setMessage(tr("Type host:/path, or add hosts to ~/.ssh/config"), false);
    }
}

// The files of a folder take the place of the hosts.
void Workspace::browse(const RemotePlace& place) {
    Remotes& remotes = services_.storage.remotes();
    browsed_ = place.host;
    // A panel that closed lives for a moment longer, and then this still comes.
    Picker* const picker = picker_.get();
    picker->wait(true);
    QTimer::singleShot(quiet_wait, picker, [this, picker, place] {
        if (picker_.get() == picker && picker->waits() && browsed_ == place.host) {
            const bool there = services_.storage.remotes().connected(place.host);
            picker->setMessage((there ? tr("Reading the folder on %1…") : tr("Connecting to %1…"))
                                   .arg(QString::fromStdString(place.host)),
                               false);
        }
    });
    using Listed = std::pair<std::string, std::vector<FolderEntry>>;
    remotes.run(
        picker, place.host,
        [path = place.path](RemoteHost& host) -> RemoteResult<Listed> {
            const auto real =
                path.starts_with('~') ? host.real_path(path) : RemoteResult<std::string>(path);
            if (!real) {
                return std::unexpected(real.error());
            }
            return host.list(*real).transform(
                [&](std::vector<FolderEntry> all) { return Listed(*real, std::move(all)); });
        },
        [this, picker, host = place.host](const RemoteResult<Listed>& listed) {
            if (picker_.get() != picker) {
                return;
            }
            browsed_.clear();
            picker->wait(false);
            if (listed) {
                showRemoteFolder({.host = host, .path = listed->first}, listed->second);
                return;
            }
            picker_->setEntries(tr("Select a host, or type host:/path"), remoteEntries());
            picker_->setMessage(Remotes::explain(listed.error(), QString::fromStdString(host)),
                                true);
        });
}

void Workspace::showRemoteFolder(const RemotePlace& folder, const std::vector<FolderEntry>& files) {
    std::vector<Picker::Entry> entries;
    entries.push_back({.title = tr("Open this folder"),
                       .detail = QString::fromStdString(folder.shown()),
                       .run = [this, path = folder.file()] { Q_EMIT folderWanted(path); }});
    if (folder.path != "/") {
        const std::string above = std::filesystem::path(folder.path).parent_path().string();
        entries.push_back(
            {.title = u"../"_s,
             .detail = tr("The folder above"),
             .run = [this, up = RemotePlace{.host = folder.host, .path = above}] { browse(up); },
             .stays = true});
    }
    for (const FolderEntry& each : files) {
        const RemotePlace place = inside(folder, each.name);
        const QString name = QString::fromStdString(each.name);
        if (each.folder) {
            entries.push_back({.title = name + u'/',
                               .document = true,
                               .run = [this, place] { browse(place); },
                               .stays = true});
        } else {
            entries.push_back({.title = name,
                               .document = true,
                               .run = [this, file = place.file()] { openFile(file); },
                               .run_aside = [this, file = place.file()] { openAside(file); }});
        }
    }
    picker_->setEntries(QString::fromStdString(folder.shown()), std::move(entries));
}

} // namespace ord
