// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ord {

// A file or folder on a host. All parts of Ord that only pass a path on use one path for it:
// "ssh:/host/etc/hosts", or "ssh:/host/~/notes" until the host has said where its home is.
struct RemotePlace {
    std::string host; // as `ssh` takes it: a name of the configuration, or user@name
    std::string path; // absolute, or from "~"
    bool operator==(const RemotePlace&) const = default;

    std::filesystem::path file() const { return "ssh:/" + host + (path == "/" ? "" : rooted()); }
    // "host:/etc/hosts", as people write it
    std::string shown() const { return host + ":" + path; }

private:
    std::string rooted() const { return path.starts_with('/') ? path : "/" + path; }
};

bool is_remote(const std::filesystem::path& file);
// An absolute path on this computer, or a place on a host
inline bool is_anywhere(const std::filesystem::path& file) {
    return file.is_absolute() || is_remote(file);
}
std::optional<RemotePlace> remote_place(const std::filesystem::path& file);
// For a file that is on a host, as is_remote() says
inline RemotePlace place_on_host(const std::filesystem::path& file) {
    return remote_place(file).value_or(RemotePlace());
}

// "host:/path", "user@host:~/path" or "host:". Nothing for the name of a file.
std::optional<RemotePlace> parse_remote(std::string_view text);

// Never the start of an option of ssh, and nothing that a shell or a path could read as more.
bool is_host_name(std::string_view host);

// Without "." and "..", and without a '/' at its end
std::string plain_remote_path(std::string_view path);

// The names in a configuration of ssh that stand for one host, in their order. Reads the files that
// it includes.
std::vector<std::string> ssh_hosts(const std::filesystem::path& config);

} // namespace ord
