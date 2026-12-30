// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/default_apps.h"

#include "core/file.h"

#include <algorithm>
#include <cstdlib>
#include <optional>
#include <set>

namespace ord {
namespace {

constexpr std::string_view defaults_group = "[Default Applications]";
constexpr std::string_view added_group = "[Added Associations]";
constexpr std::string_view cache_group = "[MIME Cache]";

std::string_view trimmed(std::string_view text) {
    constexpr std::string_view blanks = " \t\r";
    const std::size_t begin = text.find_first_not_of(blanks);
    return begin == std::string_view::npos
               ? std::string_view()
               : text.substr(begin, text.find_last_not_of(blanks) - begin + 1);
}

std::string_view key_of(std::string_view line) {
    line = trimmed(line);
    return line.starts_with('#') || line.starts_with('[') || !line.contains('=')
               ? std::string_view()
               : trimmed(line.substr(0, line.find('=')));
}

// Calls it with each line, without its end.
template <typename Function>
void for_each_line(std::string_view content, Function use) {
    while (!content.empty()) {
        const std::size_t end = std::min(content.find('\n'), content.size());
        use(content.substr(0, end));
        content.remove_prefix(std::min(end + 1, content.size()));
    }
}

std::vector<std::string> split(std::string_view text, char separator) {
    std::vector<std::string> parts;
    while (!text.empty()) {
        const std::size_t end = std::min(text.find(separator), text.size());
        if (const std::string_view part = trimmed(text.substr(0, end)); !part.empty()) {
            parts.emplace_back(part);
        }
        text.remove_prefix(std::min(end + 1, text.size()));
    }
    return parts;
}

std::string content_of(const std::filesystem::path& file) {
    const auto bytes = load_bytes(file);
    return bytes ? bytes->str() : std::string();
}

std::string environment(const char* name) {
    const char* value = std::getenv(name); // NOLINT(concurrency-mt-unsafe): nobody changes it
    return value != nullptr ? value : "";
}

std::vector<std::filesystem::path> folders(const char* name, std::string_view usual) {
    const std::string value = environment(name);
    std::vector<std::filesystem::path> found;
    for (const std::string& part : split(value.empty() ? usual : std::string_view(value), ':')) {
        found.emplace_back(part);
    }
    return found;
}

} // namespace

DefaultApps::Places DefaultApps::places() {
    const std::filesystem::path home = environment("HOME");
    const std::string config = environment("XDG_CONFIG_HOME");
    const std::string data = environment("XDG_DATA_HOME");
    std::vector<std::string> names;
    for (std::string desktop : split(environment("XDG_CURRENT_DESKTOP"), ':')) {
        std::ranges::transform(desktop, desktop.begin(), [](char c) {
            return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
        });
        if (!desktop.contains('/')) {
            names.push_back(desktop + "-mimeapps.list");
        }
    }
    names.emplace_back("mimeapps.list");

    Places places;
    const auto add = [&](const std::filesystem::path& folder, bool of_user) {
        for (const std::string& name : names) {
            places.lists.push_back(folder / name);
            if (of_user) {
                places.user_lists.push_back(folder / name);
            }
        }
    };
    add(config.empty() ? home / ".config" : std::filesystem::path(config), true);
    for (const auto& folder : folders("XDG_CONFIG_DIRS", "/etc/xdg")) {
        add(folder, false);
    }
    places.applications.push_back(
        (data.empty() ? home / ".local/share" : std::filesystem::path(data)) / "applications");
    for (const auto& folder : folders("XDG_DATA_DIRS", "/usr/local/share:/usr/share")) {
        places.applications.push_back(folder / "applications");
    }
    for (const auto& folder : places.applications) {
        add(folder, false);
    }
    return places;
}

DefaultApps::DefaultApps(Places places) : places_(std::move(places)) {}

DefaultApps::List DefaultApps::read(const std::filesystem::path& file) {
    List list;
    Choices* group = nullptr;
    const std::string content = content_of(file);
    for_each_line(content, [&](std::string_view line) {
        const std::string_view text = trimmed(line);
        if (text.starts_with('[')) {
            group = text == defaults_group                       ? &list.defaults
                    : text == added_group || text == cache_group ? &list.added
                                                                 : nullptr;
        } else if (const std::string_view key = key_of(text); group != nullptr && !key.empty()) {
            (*group)[std::string(key)] = split(text.substr(text.find('=') + 1), ';');
        }
    });
    return list;
}

std::filesystem::path DefaultApps::file_of(const std::string& id) const {
    std::error_code error;
    if (id.empty() || id.contains('/')) {
        return {};
    }
    for (const std::filesystem::path& folder : places_.applications) {
        // "kde-app.desktop" can also be kde/app.desktop.
        std::string name = id;
        for (std::size_t dash = 0;; name[dash] = '/') {
            if (std::filesystem::exists(folder / name, error)) {
                return folder / name;
            }
            dash = name.find('-');
            if (dash == std::string::npos) {
                break;
            }
        }
    }
    return {};
}

bool DefaultApps::is_installed(const std::string& id) const {
    return !file_of(id).empty();
}

std::string DefaultApps::app_of(const std::string& type) const {
    std::vector<std::string> added;
    const auto installed = [this](const std::vector<std::string>& ids) {
        const auto found =
            std::ranges::find_if(ids, [this](const std::string& id) { return is_installed(id); });
        return found != ids.end() ? *found : std::string();
    };
    const auto look = [&](const std::filesystem::path& file) {
        const List list = read(file);
        if (const auto ids = list.added.find(type); ids != list.added.end()) {
            added.insert(added.end(), ids->second.begin(), ids->second.end());
        }
        const auto ids = list.defaults.find(type);
        return ids != list.defaults.end() ? installed(ids->second) : std::string();
    };
    for (const std::filesystem::path& file : places_.lists) {
        if (std::string id = look(file); !id.empty()) {
            return id;
        }
    }
    for (const std::filesystem::path& folder : places_.applications) {
        look(folder / "mimeinfo.cache");
    }
    return installed(added);
}

std::string DefaultApps::name_of(const std::string& id) const {
    bool in_entry = false;
    std::string name;
    const std::string content = content_of(file_of(id));
    for_each_line(content, [&](std::string_view line) {
        const std::string_view text = trimmed(line);
        if (text.starts_with('[')) {
            in_entry = text == "[Desktop Entry]";
        } else if (in_entry && name.empty() && key_of(text) == "Name") {
            name = trimmed(text.substr(text.find('=') + 1));
        }
    });
    return name.empty() ? id : name;
}

std::string DefaultApps::choice_for(const std::string& type) const {
    for (const std::filesystem::path& file : places_.user_lists) {
        const List list = read(file);
        const auto ids = list.defaults.find(type);
        if (ids != list.defaults.end() && !ids->second.empty()) {
            return ids->second.front();
        }
    }
    return {};
}

bool DefaultApps::choose(const std::map<std::string, std::string>& apps) {
    bool good = true;
    for (const std::filesystem::path& file : places_.user_lists) {
        const bool for_all = file == places_.user_lists.back();
        std::map<std::string, std::string> here = apps;
        if (!for_all) { // it only matters where it has a choice of its own
            const List list = read(file);
            std::erase_if(here,
                          [&](const auto& app) { return !list.defaults.contains(app.first); });
        }
        if (here.empty()) {
            continue;
        }
        std::error_code error;
        std::string before;
        if (std::filesystem::exists(file, error)) {
            const auto bytes = load_bytes(file);
            if (!bytes) { // never replace what Ord cannot read
                good = false;
                continue;
            }
            before = bytes->str();
        } else {
            std::filesystem::create_directories(file.parent_path(), error);
        }
        const std::string after = change_default_apps(before, here);
        good = (after == before || save_file(file, Text(after), {}).has_value()) && good;
    }
    return good;
}

std::string change_default_apps(std::string_view content,
                                const std::map<std::string, std::string>& apps) {
    std::string out;
    std::set<std::string, std::less<>> done;
    std::optional<std::size_t> end; // of the group with the choices
    bool in_group = false;
    for_each_line(content, [&](std::string_view line) {
        const std::string_view text = trimmed(line);
        if (text.starts_with('[')) {
            in_group = text == defaults_group;
        }
        const std::string key(in_group ? key_of(line) : std::string_view());
        const auto app = apps.find(key);
        if (key.empty() || app == apps.end()) {
            out.append(line).append("\n");
        } else if (!app->second.empty() && done.insert(key).second) {
            out.append(key).append("=").append(app->second).append("\n");
        }
        if (in_group && !text.empty()) {
            end = out.size();
        }
    });
    std::string added;
    for (const auto& [type, app] : apps) {
        if (!app.empty() && !done.contains(type)) {
            added.append(type).append("=").append(app).append("\n");
        }
    }
    if (added.empty()) {
        return out;
    }
    if (!end) {
        out.append(out.empty() ? "" : "\n").append(defaults_group).append("\n");
        end = out.size();
    }
    return out.insert(*end, added);
}

} // namespace ord
