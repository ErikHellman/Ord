// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
// A document whose file is on another computer
#include "document.h"

#include "large_file.h"
#include "remote_log.h"
#include "remotes.h"
#include "storage.h"

#include <utility>

namespace ord {

bool Document::isRemote() const {
    return is_remote(file_);
}

QString Document::host() const {
    const auto place = remote_place(file_);
    return place ? QString::fromStdString(place->host) : QString();
}

QString Document::shownPath() const {
    return shown_path(file_);
}

void Document::setRemoteState(RemoteState state) {
    remote_state_ = state;
    if (state != NotLoaded) {
        remote_problem_.clear();
        may_sudo_ = false;
    }
    Q_EMIT remoteChanged();
}

void Document::setSudo(bool sudo) {
    if (sudo == sudo_) {
        return;
    }
    if (sudo_ && storage_ != nullptr && isRemote()) {
        storage_->remotes().useSudo(remote_place(file_)->host, false);
    }
    sudo_ = sudo;
    if (sudo_) {
        storage_->remotes().useSudo(remote_place(file_)->host, true);
        discardRecovery();
    }
    Q_EMIT remoteChanged();
}

void Document::openRemote(bool sudo) {
    const auto place = remote_place(file_);
    if (!place || storage_ == nullptr || loaded_ || remote_state_ == Connecting) {
        return;
    }
    waits_ = false;
    setRemoteState(Connecting);
    storage_->remotes().run(
        this, place->host,
        [path = place->path, sudo](RemoteHost& host) { return host.load(path, sudo); },
        [this, sudo, file = file_](const RemoteResult<RemoteFile>& result) {
            if (remote_state_ != Connecting || file != file_) {
                return;
            }
            if (result) {
                setSudo(sudo);
                showRemote(*result);
            } else if (result.error().kind == RemoteError::Kind::Cancelled) {
                waits_ = true;
                setRemoteState(NotConnected);
            } else {
                failRemote(Remotes::explain(result.error(), host()),
                           result.error().kind == RemoteError::Kind::NoPermission && !sudo);
            }
        });
}

void Document::cancelConnection() {
    if (remote_state_ == Connecting) {
        storage_->remotes().cancel(remote_place(file_)->host);
    }
}

void Document::failRemote(const QString& problem, bool may_sudo) {
    remote_problem_ = problem;
    may_sudo_ = may_sudo;
    setRemoteState(NotLoaded);
}

void Document::showRemote(const RemoteFile& file) {
    RemotePlace place = remote_place(file_).value();
    storage_->remotes().learnHome(place.host, place.path, file.path);
    place.path = file.path;
    setFile(place.file()); // "~" has a name now
    switch (file.kind) {
    case RemoteFile::Kind::Folder:
        Q_EMIT isRemoteFolder();
        return;
    case RemoteFile::Kind::Binary:
        failRemote(tr("Only text files open from a host."), false);
        return;
    case RemoteFile::Kind::Large:
        followRemote();
        return;
    case RemoteFile::Kind::Missing:
    case RemoteFile::Kind::Text:
        break;
    }
    setRemoteState(Here);
    if (file.kind == RemoteFile::Kind::Text) {
        show(file.content);
    } else {
        show(std::unexpected(std::make_error_code(std::errc::no_such_file_or_directory)));
    }
}

// ---------------------------------------------------------------- follow

bool Document::follows() const {
    return qobject_cast<LargeFile*>(viewer_) != nullptr;
}

void Document::setFollows(bool follows) {
    if (follows == this->follows() || file_.empty() || modified_ || saving()) {
        return;
    }
    if (!follows) {
        const auto* large = qobject_cast<LargeFile*>(viewer_);
        if (!isRemote()) {
            editLarge();
        } else if (large->text()->size() < large_file_size && !log_->isCut()) {
            setViewer(nullptr);
            std::exchange(log_, nullptr)->deleteLater();
            setRemoteState(NotConnected);
            openRemote(sudo_);
        }
        return;
    }
    if (isRemote()) {
        rememberPlace();
        setRemoteState(Connecting);
        followRemote();
    } else {
        openReadOnly(file_);
        if (auto* large = qobject_cast<LargeFile*>(viewer_)) {
            large->showEnd();
        }
    }
}

void Document::followRemote() {
    if (log_ != nullptr) {
        log_->deleteLater();
    }
    log_ = new RemoteLog(storage_->remotes(), *remote_place(file_), sudo_, this);
    connect(log_, &RemoteLog::told, this,
            [this](const QString& message) { setProblem(message, {}); });
    connect(log_, &RemoteLog::failed, this, [this](const QString& reason) {
        std::exchange(log_, nullptr)->deleteLater();
        if (loaded_) { // The text is still here.
            setRemoteState(Here);
            setProblem(reason, {});
        } else {
            failRemote(reason, false);
        }
    });
    const auto show = [this](const LargeFile::State* place) {
        openLarge(log_->copy(), false, [&](LargeFile& large) {
            large.setLog(log_);
            if (place != nullptr) {
                large.state = *place;
            } else {
                large.stay_at_end = wanted_place_.first == 0;
            }
        });
        if (qobject_cast<LargeFile*>(viewer_) == nullptr) {
            failRemote(tr("Only text files open from a host."), false);
        }
    };
    connect(log_, &RemoteLog::ready, this, [this, show] {
        buffer_ = TextBuffer(); // the text comes from the host when it is edited again
        saved_text_ = {};
        setRemoteState(Here);
        show(nullptr);
    });
    connect(log_, &RemoteLog::replaced, this, [this, show](quint64 begin) {
        const auto* large = qobject_cast<LargeFile*>(viewer_);
        if (large == nullptr) {
            return;
        }
        if (large->stay_at_end) {
            show(nullptr);
            return;
        }
        LargeFile::State place = large->state;
        for (std::uint64_t* each : {&place.top, &place.anchor, &place.caret}) {
            *each += begin;
        }
        show(&place);
    });
    connect(log_, &RemoteLog::grew, this, [this] {
        if (auto* large = qobject_cast<LargeFile*>(viewer_)) {
            large->look();
        }
    });
}

// ---------------------------------------------------------------- save and load again

void Document::saveWithSudo() {
    tries_sudo_ = true;
    write(file_, if_changed_ == IfChanged::Ask ? std::optional(stamp_) : std::nullopt);
}

void Document::writeRemote(const std::filesystem::path& file, std::optional<FileStamp> expected) {
    const RemotePlace place = remote_place(file).value();
    remote_error_.reset();
    const bool sudo = sudo_ || tries_sudo_;
    storage_->remotes().run(
        this, place.host,
        [path = place.path, text = text(), format = format_, expected, sudo](RemoteHost& host) {
            return host.save(path, text, format, expected, sudo);
        },
        [this, file, sudo, text = text(), format = format_](const RemoteResult<FileStamp>& result) {
            using Kind = RemoteError::Kind;
            if (result) {
                setSudo(sudo);
                saveEnded(file, text, format, *result);
                return;
            }
            const RemoteError& error = result.error();
            SaveError failed{.kind = SaveError::Kind::Remote, .code = {}, .offset = error.offset};
            if (error.kind == Kind::ChangedOnHost) {
                failed.kind = SaveError::Kind::ChangedOnDisk;
            } else if (error.kind == Kind::Unencodable) {
                failed.kind = SaveError::Kind::Unencodable;
            } else {
                remote_error_ = std::make_unique<RemoteError>(error);
            }
            saveEnded(file, text, format, std::unexpected(failed));
        });
}

void Document::reloadRemote(bool only_if_changed) {
    const RemotePlace place = remote_place(file_).value();
    // Nobody asked for a connection only because the window has the keyboard again.
    if (only_if_changed &&
        (!storage_->hasRemotes() || !storage_->remotes().connected(place.host))) {
        return;
    }
    struct Result {
        RemoteResult<RemoteFile> file;
        CommonParts same;
        bool changed = true;
    };
    storage_->remotes().run(
        this, place.host,
        [path = place.path, old = stamp_, text = text(), only_if_changed,
         sudo = sudo_](RemoteHost& host) {
            Result result{.file = std::unexpected(RemoteError()), .same = {}, .changed = false};
            if (only_if_changed) {
                const auto now = host.stamp(path, sudo);
                if (!now || *now == old || *now == FileStamp{}) {
                    return result;
                }
            }
            result = {.file = host.load(path, sudo), .same = {}};
            if (result.file && result.file->kind == RemoteFile::Kind::Text) {
                result.same = common_parts(text, result.file->content.text);
            }
            return result;
        },
        [this, text = text(), only_if_changed](const Result& result) {
            if (!result.changed || !text.same_as(this->text()) || viewer_ != nullptr) {
                return;
            }
            if (result.file && result.file->kind == RemoteFile::Kind::Text) {
                replaceBy(result.file->content, result.same);
            } else if (!only_if_changed && !result.file) {
                remote_error_ = std::make_unique<RemoteError>(result.file.error());
                setProblem(Remotes::explain(result.file.error(), host()), {});
            }
        });
}

} // namespace ord
