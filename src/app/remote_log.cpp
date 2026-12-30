// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "remote_log.h"

#include "large_file.h"

#include <QStandardPaths>

#include <chrono>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace ord {

using namespace std::chrono_literals;

namespace {

constexpr auto look_interval = 2s;
constexpr auto one_step = 250ms; // then other work on this host has its turn

} // namespace

RemoteLog::RemoteLog(Remotes& remotes, RemotePlace place, bool sudo, QObject* parent)
    : QObject(parent), remotes_(remotes), place_(std::move(place)), sudo_(sudo) {
    timer_.setSingleShot(true);
    timer_.setInterval(look_interval);
    connect(&timer_, &QTimer::timeout, this, &RemoteLog::step);
    QString problem;
    shown_ = make(place_, sudo_, false, problem);
    // Later, when somebody listens
    if (shown_.tail == nullptr) {
        QMetaObject::invokeMethod(
            this, [this, problem] { Q_EMIT failed(problem); }, Qt::QueuedConnection);
        return;
    }
    step();
}

RemoteLog::~RemoteLog() {
    drop(shown_);
    drop(whole_);
}

// A file that never has a name, so nobody else can open it, and it cannot stay behind.
RemoteLog::Copy RemoteLog::make(const RemotePlace& place, bool sudo, bool whole, QString& problem) {
    const std::filesystem::path folder =
        std::filesystem::path(
            QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation).toStdString()) /
        "ord";
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    Copy copy;
    // NOLINTNEXTLINE(*-vararg)
    copy.descriptor = ::open(folder.c_str(), O_TMPFILE | O_RDWR | O_CLOEXEC, S_IRUSR | S_IWUSR);
    if (copy.descriptor < 0) { // not on this file system
        std::string name = (folder / "log-XXXXXX").string();
        copy.descriptor = ::mkostemp(name.data(), O_CLOEXEC);
        ::unlink(name.c_str());
    }
    if (copy.descriptor < 0) {
        problem = tr("There is no place for a copy on this computer.");
        return copy;
    }
    // NOLINTNEXTLINE(*-vararg)
    const int own = ::fcntl(copy.descriptor, F_DUPFD_CLOEXEC, 0);
    copy.tail = std::make_shared<RemoteTail>(place.path, sudo, whole, own);
    return copy;
}

void RemoteLog::drop(Copy& copy) {
    if (copy.descriptor >= 0) {
        ::close(copy.descriptor);
    }
    copy = {};
}

std::filesystem::path RemoteLog::copy() const {
    return "/proc/self/fd/" + std::to_string(shown_.descriptor);
}

void RemoteLog::step() {
    if (std::exchange(running_, true)) {
        return;
    }
    remotes_.run(
        this, place_.host,
        [tail = shown_.tail](RemoteHost& host) { return tail->step(host, one_step); },
        [this, tail = shown_.tail](const RemoteResult<RemoteTail::State>& state) {
            running_ = false;
            if (tail != shown_.tail) { // The whole file took its place.
                step();
                return;
            }
            if (!state) {
                problem_ = Remotes::explain(state.error(), QString::fromStdString(place_.host));
                if (!ready_) {
                    Q_EMIT failed(problem_);
                } else if (whole_.tail != nullptr) {
                    drop(whole_);
                }
                Q_EMIT changed();
                return;
            }
            problem_.clear();
            shown_.state = *state;
            const bool more = state->missing > 0;
            if (!ready_ && !more) {
                ready_ = true;
                Q_EMIT ready();
            } else if (ready_) {
                Q_EMIT grew();
            }
            Q_EMIT changed();
            more ? step() : timer_.start();
        });
}

void RemoteLog::stepWhole() {
    remotes_.run(
        this, place_.host,
        [tail = whole_.tail](RemoteHost& host) { return tail->step(host, one_step); },
        [this, tail = whole_.tail](const RemoteResult<RemoteTail::State>& state) {
            if (tail != whole_.tail) {
                return; // cancelled
            }
            if (!state) {
                Q_EMIT told(Remotes::explain(state.error(), QString::fromStdString(place_.host)));
                drop(whole_);
                Q_EMIT changed();
                return;
            }
            whole_.state = *state;
            if (state->missing > 0) {
                Q_EMIT changed();
                stepWhole();
                return;
            }
            // The old copy lives until the viewer has left it.
            Copy old = std::exchange(shown_, std::exchange(whole_, {}));
            Q_EMIT replaced(old.state.begin);
            drop(old);
            Q_EMIT changed();
        });
}

void RemoteLog::act() {
    if (isLost()) {
        problem_.clear();
        Q_EMIT changed();
        step();
    } else if (whole_.tail != nullptr) {
        drop(whole_);
        Q_EMIT changed();
    } else if (shown_.state.cut) {
        QString problem;
        whole_ = make(place_, sudo_, true, problem);
        if (whole_.tail == nullptr) {
            Q_EMIT told(problem);
            return;
        }
        Q_EMIT changed();
        stepWhole();
    }
}

QString RemoteLog::part() const {
    if (whole_.tail != nullptr) {
        const std::uint64_t size = whole_.state.size;
        return tr("Loading %1 of %2")
            .arg(LargeFile::nameOf(size - whole_.state.missing), LargeFile::nameOf(size));
    }
    return shown_.state.cut ? tr("Last %1 of %2")
                                  .arg(LargeFile::nameOf(RemoteTail::shown),
                                       LargeFile::nameOf(shown_.state.size))
                            : LargeFile::nameOf(shown_.state.size);
}

QString RemoteLog::state() const {
    return isLost() ? tr("Connection lost") : tr("Following");
}

QString RemoteLog::action() const {
    return isLost()                 ? tr("Try Again")
           : whole_.tail != nullptr ? tr("Cancel")
           : shown_.state.cut       ? tr("Load Whole File")
                                    : QString();
}

} // namespace ord
