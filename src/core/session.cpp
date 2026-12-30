// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/session.h"

#include "core/fields.h"
#include "core/file.h"
#include "core/remote_path.h"

#include <algorithm>
#include <utility>

namespace ord {
namespace {

constexpr std::string_view session_signature = "ORD-SESSION-1 ";
constexpr std::string_view folders_signature = "ORD-FOLDERS-1 ";
// More than anybody has, so a damaged file cannot use up the memory.
constexpr std::size_t most_windows = 200;
constexpr std::size_t most_files = 10'000;
constexpr std::size_t widest = 100'000;
constexpr double parts = 10'000;

} // namespace

void Session::Window::remove(std::size_t tab) {
    tabs.erase(tabs.begin() + static_cast<std::ptrdiff_t>(tab));
    const auto moved = [tab](std::size_t index) { return index > tab ? index - 1 : index; };
    if (beside == tab) {
        beside.reset();
    } else if (current == tab && beside) { // the other side gets the window
        current = moved(*beside);
        beside.reset();
    } else {
        current = std::min(moved(current), tabs.empty() ? 0 : tabs.size() - 1);
        if (beside) {
            beside = moved(*beside);
        }
    }
}

std::string Session::encode() const {
    std::string out(session_signature);
    const auto number = [&out](std::size_t value) { put_field(out, std::to_string(value)); };
    number(windows.size());
    for (const Window& window : windows) {
        put_field(out, window.folder.native());
        number(window.tabs.size());
        for (const Tab& tab : window.tabs) {
            put_field(out, tab.file.native());
            put_field(out, tab.copy);
            put_field(out, tab.language);
            number(tab.read_only ? 1 : 0);
        }
        number(window.current);
        number(window.beside.transform([](std::size_t tab) { return tab + 1; }).value_or(0));
        number(window.beside_is_left ? 1 : 0);
        number(static_cast<std::size_t>(std::clamp(window.split, 0.0, 1.0) * parts));
        number(static_cast<std::size_t>(std::max(window.width, 0)));
        number(static_cast<std::size_t>(std::max(window.height, 0)));
        number(window.maximized ? 1 : 0);
    }
    return out;
}

std::optional<Session> Session::decode(std::string_view bytes) {
    if (!bytes.starts_with(session_signature)) {
        return std::nullopt;
    }
    FieldReader reader(bytes.substr(session_signature.size()));
    Session session;
    const std::size_t count = reader.number();
    if (count > most_windows) {
        return std::nullopt;
    }
    for (std::size_t i = 0; i < count && reader.valid; ++i) {
        Window window;
        window.folder = std::string(reader.field());
        const std::size_t files = reader.number();
        if (files > most_files) {
            return std::nullopt;
        }
        for (std::size_t j = 0; j < files && reader.valid; ++j) {
            Tab tab;
            tab.file = std::string(reader.field());
            tab.copy = reader.field();
            tab.language = reader.field();
            tab.read_only = reader.number() != 0;
            reader.valid = reader.valid && !tab.copy.contains('/') &&
                           (tab.file.empty() ? !tab.copy.empty() : is_anywhere(tab.file));
            window.tabs.push_back(std::move(tab));
        }
        window.current = reader.number();
        if (const std::size_t beside = reader.number(); beside != 0) {
            window.beside = beside - 1;
        }
        window.beside_is_left = reader.number() != 0;
        const std::size_t split = reader.number();
        window.split = static_cast<double>(split) / parts;
        const std::size_t width = reader.number();
        const std::size_t height = reader.number();
        window.maximized = reader.number() != 0;
        reader.valid =
            reader.valid && width <= widest && height <= widest && window.split <= 1 &&
            (window.current < files || (files == 0 && window.current == 0)) &&
            (!window.beside || (*window.beside < files && window.beside != window.current)) &&
            (window.folder.empty() || is_anywhere(window.folder));
        if (reader.valid) {
            window.width = static_cast<int>(width);
            window.height = static_cast<int>(height);
        }
        session.windows.push_back(std::move(window));
    }
    return reader.valid && reader.at_end() ? std::optional(std::move(session)) : std::nullopt;
}

void OpenFolders::load() {
    if (std::exchange(loaded_, true)) {
        return;
    }
    const auto content = load_bytes(file_);
    if (!content) {
        return;
    }
    const std::string bytes = content->str();
    if (!bytes.starts_with(folders_signature)) {
        return;
    }
    FieldReader reader(std::string_view(bytes).substr(folders_signature.size()));
    std::vector<Entry> entries;
    while (!reader.at_end() && entries.size() < most) {
        Entry entry{.root = std::string(reader.field()), .open = {}};
        const std::size_t count = reader.number();
        if (!reader.valid || count > most_in_one) {
            return;
        }
        for (std::size_t i = 0; i < count; ++i) {
            entry.open.emplace_back(reader.field());
        }
        if (!reader.valid) {
            return;
        }
        entries.push_back(std::move(entry));
    }
    entries_ = std::move(entries);
}

std::vector<std::string> OpenFolders::find(const std::filesystem::path& root) {
    const std::scoped_lock lock(mutex_);
    load();
    const auto found = std::ranges::find(entries_, root.native(), &Entry::root);
    return found != entries_.end() ? found->open : std::vector<std::string>();
}

void OpenFolders::set(const std::filesystem::path& root, std::vector<std::string> open) {
    const std::scoped_lock lock(mutex_);
    load();
    std::erase_if(entries_, [&](const Entry& entry) { return entry.root == root.native(); });
    if (entries_.size() == most) {
        entries_.erase(entries_.begin());
    }
    open.resize(std::min(open.size(), most_in_one));
    entries_.push_back({.root = root.native(), .open = std::move(open)});
    changed_ = true;
}

void OpenFolders::clear() {
    const std::scoped_lock lock(mutex_);
    loaded_ = true;
    changed_ = true;
    entries_.clear();
}

bool OpenFolders::save() {
    std::string out(folders_signature);
    {
        const std::scoped_lock lock(mutex_);
        if (!std::exchange(changed_, false)) {
            return true;
        }
        for (const Entry& entry : entries_) {
            put_field(out, entry.root);
            put_field(out, std::to_string(entry.open.size()));
            for (const std::string& path : entry.open) {
                put_field(out, path);
            }
        }
    }
    std::error_code error;
    std::filesystem::create_directories(file_.parent_path(), error);
    return !error && save_file(file_, Text(out), {}).has_value();
}

} // namespace ord
