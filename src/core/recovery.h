// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/file.h"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ord {

// Unsaved text, with all that is necessary to open it again after a crash.
struct RecoveryCopy {
    std::filesystem::path file; // empty for an untitled document
    std::string title;          // of an untitled document
    TextFormat format;
    FileStamp stamp; // of the file when it was read, to see a change by another program
    std::size_t caret = 0;
    Text text; // or the bytes of a file that is no text
    bool is_bytes = false;
};

// A folder with one file for each document that has unsaved text. Never beside the document.
class RecoveryStore {
public:
    // $XDG_STATE_HOME/ord/recovery, or ~/.local/state/ord/recovery.
    static std::filesystem::path default_folder();

    explicit RecoveryStore(std::filesystem::path folder);
    const std::filesystem::path& folder() const { return folder_; }

    // An unused name for a document. The first one also makes a lock file, which tells other
    // running programs that these copies are in use. Copies of this object share the lock.
    std::string new_id() const;

    // Replaces the copy of this document as a whole. Can run on another thread.
    std::expected<void, std::error_code> write(const std::string& id,
                                               const RecoveryCopy& copy) const;
    void remove(const std::string& id) const;

    // The copies in the folder, oldest first. Files that cannot be read stay on the disk.
    std::vector<std::string> ids() const;
    // Those of a program that has ended, so the text is in no window.
    std::vector<std::string> abandoned() const;
    // Gives an abandoned copy a new name that belongs to this program. Nothing if another
    // program was faster.
    std::optional<std::string> adopt(const std::string& id) const;
    std::optional<RecoveryCopy> read(const std::string& id) const;

private:
    std::filesystem::path path_of(const std::string& id) const;

    struct Session;

    std::filesystem::path folder_;
    std::shared_ptr<Session> session_;
};

} // namespace ord
