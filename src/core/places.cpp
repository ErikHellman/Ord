// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/places.h"

#include "core/file.h"
#include "core/recovery.h"

#include <algorithm>
#include <sstream>
#include <utility>

namespace ord {
namespace {

constexpr std::string_view signature = "ord-places 1";

// FNV-1a. The same in all versions, because it is in the file.
std::uint64_t hash_of(const std::filesystem::path& path) {
    std::uint64_t hash = 0xcbf29ce484222325U;
    for (const char c : path.native()) {
        hash = (hash ^ static_cast<unsigned char>(c)) * 0x100000001b3U;
    }
    return hash;
}

} // namespace

std::filesystem::path Places::default_file() {
    return RecoveryStore::default_folder().parent_path() / "places";
}

void Places::load() {
    if (std::exchange(loaded_, true)) {
        return;
    }
    const auto content = load_bytes(file_);
    if (!content) {
        return;
    }
    std::istringstream lines(content->str());
    std::string line;
    if (!std::getline(lines, line) || line != signature) {
        return;
    }
    while (entries_.size() < most && std::getline(lines, line)) {
        std::istringstream fields(line);
        Entry entry{};
        if (fields >> std::hex >> entry.hash >> std::dec >> entry.place.anchor >>
            entry.place.caret >> entry.place.top) {
            entries_.push_back(entry);
        }
    }
}

std::optional<Place> Places::find(const std::filesystem::path& of) {
    const std::scoped_lock lock(mutex_);
    load();
    const auto found = std::ranges::find(entries_, hash_of(of), &Entry::hash);
    return found != entries_.end() ? std::optional(found->place) : std::nullopt;
}

void Places::set(const std::filesystem::path& of, Place place) {
    const std::scoped_lock lock(mutex_);
    load();
    const std::uint64_t hash = hash_of(of);
    const auto old = std::ranges::find(entries_, hash, &Entry::hash);
    if (old != entries_.end()) {
        entries_.erase(old);
    } else if (entries_.size() == most) {
        entries_.erase(entries_.begin());
    }
    entries_.push_back({.hash = hash, .place = place});
    changed_ = true;
}

bool Places::save() {
    std::ostringstream out;
    {
        const std::scoped_lock lock(mutex_);
        if (!std::exchange(changed_, false)) {
            return true;
        }
        out << signature << '\n';
        for (const Entry& entry : entries_) {
            out << std::hex << entry.hash << std::dec << ' ' << entry.place.anchor << ' '
                << entry.place.caret << ' ' << entry.place.top << '\n';
        }
    }
    std::error_code error;
    std::filesystem::create_directories(file_.parent_path(), error);
    return !error && save_file(file_, Text(out.str()), {}).has_value();
}

} // namespace ord
