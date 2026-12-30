// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/remote_path.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <glob.h>

namespace ord {
namespace {

constexpr std::string_view scheme = "ssh:/";
constexpr std::size_t longest_host = 300;
constexpr int deepest_include = 8;
constexpr std::size_t most_hosts = 5'000;

bool is_space(char each) {
    return each == ' ' || each == '\t' || each == '\r';
}

// The words of a line of the configuration. A word can be in quotes, and '=' can be after the
// first.
std::vector<std::string> words_of(std::string_view line) {
    std::vector<std::string> words;
    std::size_t at = 0;
    while (true) {
        while (at < line.size() && (is_space(line[at]) || (words.size() == 1 && line[at] == '='))) {
            ++at;
        }
        if (at == line.size() || line[at] == '#') {
            return words;
        }
        std::string word;
        bool quoted = false;
        for (; at < line.size(); ++at) {
            const char each = line[at];
            if (each == '"') {
                quoted = !quoted;
            } else if (!quoted && (is_space(each) || (words.empty() && each == '='))) {
                break;
            } else {
                word += each;
            }
        }
        words.push_back(std::move(word));
    }
}

void read_config(const std::filesystem::path& file, const std::filesystem::path& folder, int depth,
                 std::vector<std::string>& hosts) {
    std::ifstream in(file);
    std::string line;
    while (hosts.size() < most_hosts && std::getline(in, line)) {
        const std::vector<std::string> words = words_of(line);
        if (words.size() < 2) {
            continue;
        }
        std::string key = words[0];
        std::ranges::transform(key, key.begin(),
                               [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        for (std::size_t i = 1; i < words.size(); ++i) {
            const std::string& word = words[i];
            if (key == "host") {
                if (is_host_name(word) && word.find_first_of("*?!") == std::string::npos &&
                    !std::ranges::contains(hosts, word)) {
                    hosts.push_back(word);
                }
            } else if (key == "include" && depth < deepest_include) {
                // From the folder of the configuration, also in a file that is included
                std::filesystem::path pattern = folder / word;
                if (word.starts_with("~/")) {
                    pattern = folder.parent_path() / word.substr(2);
                }
                glob_t found{};
                if (::glob(pattern.c_str(), 0, nullptr, &found) == 0) { // NOLINT(concurrency-*)
                    for (std::size_t each = 0; each < found.gl_pathc; ++each) {
                        read_config(found.gl_pathv[each], folder, depth + 1, hosts);
                    }
                }
                ::globfree(&found);
            }
        }
    }
}

} // namespace

bool is_remote(const std::filesystem::path& file) {
    return file.native().starts_with(scheme);
}

std::optional<RemotePlace> remote_place(const std::filesystem::path& file) {
    if (!is_remote(file)) {
        return std::nullopt;
    }
    const std::string_view rest = std::string_view(file.native()).substr(scheme.size());
    const std::size_t slash = rest.find('/');
    const std::string_view host = rest.substr(0, slash);
    if (!is_host_name(host)) {
        return std::nullopt;
    }
    std::string_view path = slash == std::string_view::npos ? "/" : rest.substr(slash);
    if (path == "/~" || path.starts_with("/~/")) {
        path.remove_prefix(1);
    }
    return RemotePlace{.host = std::string(host), .path = plain_remote_path(path)};
}

std::optional<RemotePlace> parse_remote(std::string_view text) {
    // An address of IPv6 is in brackets.
    const std::size_t from = text.find('[') < text.find(':') ? text.find(']') : 0;
    const std::size_t colon =
        from == std::string_view::npos ? std::string_view::npos : text.find(':', from);
    if (colon == std::string_view::npos || !is_host_name(text.substr(0, colon))) {
        return std::nullopt;
    }
    const std::string_view path = text.substr(colon + 1);
    if (!path.empty() && !path.starts_with('/') && path != "~" && !path.starts_with("~/")) {
        return std::nullopt;
    }
    return RemotePlace{.host = std::string(text.substr(0, colon)),
                       .path = path.empty() ? "~" : plain_remote_path(path)};
}

bool is_host_name(std::string_view host) {
    return !host.empty() && host.size() <= longest_host && !host.starts_with('-') && host != "." &&
           host != ".." && std::ranges::all_of(host, [](unsigned char each) {
               return each > ' ' && each != 0x7F &&
                      std::string_view("/\\'\"`$;&|<>(){}").find(static_cast<char>(each)) ==
                          std::string_view::npos;
           });
}

std::string plain_remote_path(std::string_view path) {
    std::string plain = std::filesystem::path(path).lexically_normal().string();
    while (plain.starts_with("//")) {
        plain.erase(0, 1);
    }
    while (plain.size() > 1 && plain.ends_with('/')) {
        plain.pop_back();
    }
    return plain;
}

std::vector<std::string> ssh_hosts(const std::filesystem::path& config) {
    std::vector<std::string> hosts;
    read_config(config, config.parent_path(), 0, hosts);
    return hosts;
}

} // namespace ord
