// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstdint>
#include <deque>
#include <expected>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ord {

struct SftpError {
    // The numbers of the protocol, and Broken for a host that breaks its rules
    // NOLINTNEXTLINE(performance-enum-size)
    enum Code : std::uint32_t {
        NoSuchFile = 2,
        NoPermission = 3,
        Failure = 4,
        Lost = 7,
        Unsupported = 8,
        Broken = 100
    };
    std::uint32_t code = Failure;
    std::string message;
};
template <typename Value>
using SftpResult = std::expected<Value, SftpError>;

struct SftpAttributes {
    std::optional<std::uint64_t> size;
    std::optional<std::pair<std::uint32_t, std::uint32_t>> owner; // user and group
    std::optional<std::uint32_t> mode;                            // with the kind of file
    std::optional<std::pair<std::uint32_t, std::uint32_t>> times; // access and change

    bool is_folder() const { return mode && (*mode & 0170000U) == 0040000U; }
    bool is_link() const { return mode && (*mode & 0170000U) == 0120000U; }
    bool is_file() const { return !mode || (*mode & 0170000U) == 0100000U; }
};

// The two ends of a connection. Both functions wait.
struct SftpChannel {
    std::function<bool(std::string_view bytes)> send;
    // Fills all of it, or gives false at the end.
    std::function<bool(std::span<char> bytes)> receive;
};

// Speaks version 3 of the SSH File Transfer Protocol, which OpenSSH has. Sends many requests before
// the first answer comes, so that a slow connection is used well. For one thread.
class Sftp {
public:
    struct Entry {
        std::string name;
        std::string line; // as "ls -l" has it
        SftpAttributes attributes;
    };
    using Handle = std::string;
    // NOLINTNEXTLINE(performance-enum-size): the size in a packet
    enum Open : std::uint32_t {
        Read = 1,
        Write = 2,
        Create = 8,
        Truncate = 16,
        New = 32 // with Create: fails if there is a file
    };

    explicit Sftp(SftpChannel channel) : channel_(std::move(channel)) {}

    SftpResult<void> start();
    bool has(std::string_view extension) const { return extensions_.contains(extension); }

    SftpResult<SftpAttributes> stat(std::string_view path);
    SftpResult<SftpAttributes> stat_handle(const Handle& handle);
    // Of many files at once. Nothing for one that has none.
    SftpResult<std::vector<std::optional<SftpAttributes>>>
    stat_all(const std::vector<std::string>& paths);
    SftpResult<std::string> real_path(std::string_view path);
    // The folders one by one, or why one of them cannot be read
    SftpResult<std::vector<SftpResult<std::vector<Entry>>>>
    list(const std::vector<std::string>& folders);

    SftpResult<Handle> open(std::string_view path, std::uint32_t how,
                            std::optional<std::uint32_t> mode = {});
    SftpResult<void> close(const Handle& handle);
    // Gives `sink` the bytes from this place in their order, until the end of the file, `most`
    // bytes, or until it returns false.
    SftpResult<void> read(const Handle& handle, std::uint64_t from, std::uint64_t most,
                          const std::function<bool(std::string_view)>& sink);
    SftpResult<void> write(const Handle& handle, std::uint64_t at, std::string_view bytes);
    // Waits for the answers to all writes.
    SftpResult<void> flush();
    SftpResult<void> set(const Handle& handle, const SftpAttributes& attributes);
    SftpResult<void> sync(const Handle& handle); // does nothing if the host cannot
    // All of a file to the start of another one, on the host
    SftpResult<void> copy(const Handle& from, const Handle& to);

    SftpResult<void> remove(std::string_view path);
    SftpResult<void> rename(std::string_view from, std::string_view to); // fails if `to` exists
    SftpResult<void> replace(std::string_view from, std::string_view to);

private:
    struct Packet {
        std::uint8_t type = 0;
        std::string body; // after the number of the request
    };
    std::uint32_t request(std::uint8_t type, std::string_view body);
    SftpResult<Packet> answer(std::uint32_t number);
    SftpResult<std::string> packet();
    SftpResult<void> status(std::uint32_t number);
    SftpResult<SftpAttributes> attributes(std::uint32_t number);
    SftpResult<Handle> handle(std::uint32_t number);

    SftpChannel channel_;
    std::uint32_t next_ = 0;
    bool lost_ = false;
    std::map<std::uint32_t, Packet> early_; // answers that somebody asks for later
    std::map<std::string, std::string, std::less<>> extensions_;
    std::deque<std::uint32_t> writes_;
};

} // namespace ord
