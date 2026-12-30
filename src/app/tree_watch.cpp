// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "tree_watch.h"

#include "core/folder.h"

#include <QCoreApplication>
#include <QPointer>

#include <array>
#include <cstring>
#include <mutex>
#include <string>
#include <sys/inotify.h>
#include <unistd.h>
#include <unordered_map>
#include <utility>

namespace ord {
namespace {

constexpr std::uint32_t events = IN_CLOSE_WRITE | IN_CREATE | IN_DELETE | IN_MOVED_FROM |
                                 IN_MOVED_TO | IN_ONLYDIR | IN_DONT_FOLLOW;

} // namespace

struct TreeWatch::State {
    std::mutex mutex;
    std::unordered_map<int, std::filesystem::path> trees; // the watched folders of trees
};

TreeWatch::TreeWatch(QObject* parent)
    : QObject(parent), descriptor_(::inotify_init1(IN_NONBLOCK | IN_CLOEXEC)),
      state_(std::make_unique<State>()) {
    if (descriptor_ >= 0) {
        notifier_ = std::make_unique<QSocketNotifier>(descriptor_, QSocketNotifier::Read);
        connect(notifier_.get(), &QSocketNotifier::activated, this, &TreeWatch::read);
    }
}

TreeWatch::~TreeWatch() {
    stop_.request_stop();
    notifier_.reset();
    // The worker may still use it, so it closes the descriptor as its last task.
    if (descriptor_ >= 0) {
        worker_.run([descriptor = descriptor_] { ::close(descriptor); });
    }
}

void TreeWatch::addFolder(const std::filesystem::path& folder) {
    if (descriptor_ >= 0) {
        ::inotify_add_watch(descriptor_, folder.c_str(), events | IN_MODIFY);
    }
}

void TreeWatch::addTree(const std::filesystem::path& root) {
    worker_.run([this, self = QPointer(this), root, stop = stop_.get_token()] {
        std::vector<std::filesystem::path> folders{root};
        while (!folders.empty() && !stop.stop_requested()) {
            const std::filesystem::path folder = std::move(folders.back());
            folders.pop_back();
            const int watch = ::inotify_add_watch(descriptor_, folder.c_str(), events);
            if (watch < 0) {
                continue;
            }
            {
                const std::scoped_lock lock(state_->mutex);
                if (state_->trees.size() >= most_folders) {
                    return;
                }
                state_->trees[watch] = folder;
            }
            const auto entries = list_folder(folder);
            for (const FolderEntry& entry : entries.value_or(std::vector<FolderEntry>())) {
                if (entry.folder && !entry.link && !holds_work_of_tools(entry.name)) {
                    folders.push_back(folder / entry.name);
                }
            }
        }
        // What changed before a folder had its watch would go unseen.
        if (!stop.stop_requested()) {
            QMetaObject::invokeMethod(QCoreApplication::instance(), [self] {
                if (self != nullptr) {
                    Q_EMIT self->changed();
                }
            });
        }
    });
}

void TreeWatch::read() {
    alignas(inotify_event) std::array<char, 16'384> buffer{};
    bool any = false;
    for (;;) {
        const ssize_t size = ::read(descriptor_, buffer.data(), buffer.size());
        if (size <= 0) {
            break;
        }
        for (std::size_t at = 0; std::cmp_less(at, size);) {
            inotify_event event{};
            std::memcpy(&event, &buffer.at(at), sizeof(event));
            const char* begin = &buffer.at(at) + sizeof(event);
            const std::string name(event.len > 0 ? begin : "");
            at += sizeof(event) + event.len;
            const std::scoped_lock lock(state_->mutex);
            const auto folder = state_->trees.find(event.wd);
            if ((event.mask & IN_IGNORED) != 0) {
                if (folder != state_->trees.end()) {
                    state_->trees.erase(folder);
                }
                continue;
            }
            // Git makes a file with this name before each change.
            if (!name.ends_with(".lock")) {
                any = true;
            }
            constexpr std::uint32_t arrived = std::uint32_t{IN_CREATE} | std::uint32_t{IN_MOVED_TO};
            const bool new_folder = (event.mask & IN_ISDIR) != 0 && (event.mask & arrived) != 0;
            if (new_folder && folder != state_->trees.end() && !holds_work_of_tools(name) &&
                name != ".git") {
                addTree(folder->second / name);
            }
        }
    }
    if (any) {
        Q_EMIT changed();
    }
}

} // namespace ord
