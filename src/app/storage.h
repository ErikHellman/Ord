// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/places.h"
#include "core/recovery.h"
#include "core/session.h"
#include "file_watch.h"
#include "remotes.h"
#include "worker.h"

namespace ord {

// Reads and writes files on a thread of its own, one after another, so that a slow disk never
// stops the window. The destructor finishes all that waits.
class Storage {
public:
    explicit Storage(std::filesystem::path recovery_folder = RecoveryStore::default_folder())
        : recovery_(std::move(recovery_folder)),
          places_(recovery_.folder().parent_path() / "places"),
          folders_(recovery_.folder().parent_path() / "folders"),
          session_file_(recovery_.folder().parent_path() / "session") {}

    void run(std::function<void()> task) { worker_.run(std::move(task)); }
    const RecoveryStore& recovery() const { return recovery_; }
    FileWatch& watch() { return watch_; }
    // The files of other computers
    Remotes& remotes() {
        if (remotes_ == nullptr) {
            remotes_ = std::make_unique<Remotes>();
            for (const auto& each : std::exchange(remotes_wanted_, {})) {
                each(*remotes_);
            }
        }
        return *remotes_;
    }
    bool hasRemotes() const { return remotes_ != nullptr; }
    // Runs when the first host is needed, which is mostly never.
    void whenRemote(std::function<void(Remotes&)> then) {
        remotes_wanted_.push_back(std::move(then));
    }

    std::optional<Place> placeIn(const std::filesystem::path& file) { return places_.find(file); }
    void rememberPlace(const std::filesystem::path& file, Place place) {
        places_.set(file, place);
        run([this] { places_.save(); }); // does nothing if an earlier one wrote this place too
    }
    // The first use reads a file, so not on the thread of the window.
    OpenFolders& openFolders() { return folders_; }
    void rememberFolders(const std::filesystem::path& root, std::vector<std::string> open) {
        run([this, root, open = std::move(open)] {
            folders_.set(root, open);
            folders_.save();
        });
    }
    // The windows and tabs of the last time
    std::optional<Session> readSession() const {
        const auto content = load_bytes(session_file_);
        return content ? Session::decode(content->str()) : std::nullopt;
    }
    void rememberSession(Session session) {
        if (session != session_) {
            session_ = std::move(session);
            run([file = session_file_, bytes = session_->encode()] {
                std::error_code error;
                std::filesystem::create_directories(file.parent_path(), error);
                std::ignore = save_file(file, Text(bytes), {});
            });
        }
    }

private:
    RecoveryStore recovery_;
    Places places_;
    OpenFolders folders_;
    std::filesystem::path session_file_;
    std::optional<Session> session_; // that the file has
    FileWatch watch_;
    std::vector<std::function<void(Remotes&)>> remotes_wanted_;
    std::unique_ptr<Remotes> remotes_;
    Worker worker_; // the last member, because its tasks use the others
};

} // namespace ord
