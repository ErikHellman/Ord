// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "repository.h"

#include "git_runner.h"

#include "core/remote_path.h"

#include <QCoreApplication>
#include <QDir>
#include <QPointer>

#include <algorithm>

namespace ord {
namespace {

constexpr int first_wait_ms = 200;
constexpr qint64 shortest_pause_ms = 1'000;
constexpr qint64 longest_pause_ms = 60'000;
constexpr qint64 pause_factor = 5;
constexpr std::size_t shown_hash = 8;

} // namespace

Repository::Repository(GitPlace place) : place_(std::move(place)) {
    delay_.setSingleShot(true);
    connect(&delay_, &QTimer::timeout, this, &Repository::start);
    connect(&watch_, &TreeWatch::changed, this, [this] {
        refresh();
        Q_EMIT touched();
    });
    // The home folder has too many files.
    const std::filesystem::path home = QDir::homePath().toStdString();
    everything_ = std::ranges::mismatch(place_.root, home).in1 != place_.root.end();
    delay_.start(first_wait_ms);
}

Repository::~Repository() {
    stop_.request_stop();
}

QString Repository::branch() const {
    return QString::fromStdString(state_.branch.empty() ? state_.commit.substr(0, shown_hash)
                                                        : state_.branch);
}

void Repository::refresh() {
    if (running_) {
        again_ = true;
    } else if (!delay_.isActive()) {
        constexpr qint64 together_ms = 50; // one save makes several changes
        delay_.start(static_cast<int>(std::max(together_ms, pause_.remainingTime())));
    }
}

void Repository::start() {
    running_ = true;
    again_ = false;
    since_.start();
    worker_.run([self = QPointer(this), place = place_, everything = everything_,
                 stop = stop_.get_token()] {
        const auto output = run_git(
            {.folder = place.root,
             .arguments = {"status", "--porcelain=v2", "--branch", "-z",
                           "--ignore-submodules=dirty",
                           everything ? "--untracked-files=normal" : "--untracked-files=no"}},
            stop);
        if (stop.stop_requested()) {
            return;
        }
        auto state = output ? std::optional(parse_git_status(*output)) : std::nullopt;
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, state = std::move(state)] {
            if (self == nullptr) {
                return;
            }
            self->running_ = false;
            if (state && !self->known_) {
                // From now on it is of use to know what changes.
                self->watch_.addFolder(self->place_.git);
                self->watch_.addFolder(self->place_.git / "logs");
                if (self->everything_) {
                    self->watch_.addTree(self->place_.root);
                }
            }
            if (state && (!self->known_ || *state != self->state_)) {
                self->state_ = *state;
                self->known_ = true;
                Q_EMIT self->changed();
            }
            // A slow repository gets more time without git.
            self->pause_.setRemainingTime(std::clamp(self->since_.elapsed() * pause_factor,
                                                     shortest_pause_ms, longest_pause_ms));
            if (self->again_) {
                self->refresh();
            }
        });
    });
}

std::shared_ptr<Repository> Git::repositoryOf(const std::filesystem::path& path) {
    const auto place = is_remote(path) ? std::nullopt : find_repository(path);
    if (!place) {
        return nullptr;
    }
    std::weak_ptr<Repository>& entry = repositories_[place->root];
    std::shared_ptr<Repository> repository = entry.lock();
    if (repository == nullptr) {
        repository = std::make_shared<Repository>(*place);
        entry = repository;
    }
    return repository;
}

void Git::refresh() {
    std::erase_if(repositories_, [](const auto& entry) { return entry.second.expired(); });
    for (const auto& [root, entry] : repositories_) {
        if (const auto repository = entry.lock()) {
            repository->refresh();
        }
    }
}

} // namespace ord
