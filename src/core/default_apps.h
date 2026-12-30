// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace ord {

// Which app opens a type of file, by the rules of freedesktop.org for mimeapps.list.
class DefaultApps {
public:
    struct Places {
        // Files with the choices, the most important first. Ord only writes those of the user.
        std::vector<std::filesystem::path> lists;
        std::vector<std::filesystem::path> user_lists;   // the last one is for all desktops
        std::vector<std::filesystem::path> applications; // folders with .desktop files
    };
    // From the environment
    static Places places();

    explicit DefaultApps(Places places);

    // The name of the .desktop file, such as "ord.desktop". Empty if there is none.
    std::string app_of(const std::string& type) const;
    // How the user knows it. The id if there is no such app.
    std::string name_of(const std::string& id) const;
    bool is_installed(const std::string& id) const;
    // What the user has chosen for this type. Empty without a choice.
    std::string choice_for(const std::string& type) const;
    // Changes the choices of the user, by type. An empty app takes the choice away.
    bool choose(const std::map<std::string, std::string>& apps);

private:
    using Choices = std::map<std::string, std::vector<std::string>, std::less<>>;
    struct List {
        Choices defaults;
        Choices added;
    };
    static List read(const std::filesystem::path& file);
    std::filesystem::path file_of(const std::string& id) const;

    Places places_;
};

// The content of a mimeapps.list with other choices. All else stays as it is.
std::string change_default_apps(std::string_view content,
                                const std::map<std::string, std::string>& apps);

} // namespace ord
