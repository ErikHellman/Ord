// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/sftp.h"

#include <algorithm>
#include <array>
#include <tuple>
#include <utility>

namespace ord {
namespace {

enum Type : std::uint8_t {
    Init = 1,
    Version = 2,
    OpenFile = 3,
    CloseHandle = 4,
    ReadPart = 5,
    WritePart = 6,
    StatHandle = 8,
    SetStatHandle = 10,
    OpenFolder = 11,
    ReadFolder = 12,
    Remove = 13,
    RealPath = 16,
    Stat = 17,
    Rename = 18,
    Status = 101,
    HandleIs = 102,
    Data = 103,
    Name = 104,
    Attributes = 105,
    Extended = 200
};
// The size that they have in a packet
// NOLINTNEXTLINE(performance-enum-size)
enum Flag : std::uint32_t { HasSize = 1, HasOwner = 2, HasMode = 4, HasTimes = 8 };
constexpr std::uint32_t has_more = 0x80000000U;

constexpr std::uint32_t end_of_file = 1; // a status
constexpr std::uint32_t largest_packet = 1U << 20U;
constexpr std::uint32_t part = 32'768; // that every host must take
constexpr std::size_t most_requests = 64;
constexpr std::size_t most_entries = 500'000;

void put(std::string& out, std::uint32_t value) {
    for (const unsigned shift : {24U, 16U, 8U, 0U}) {
        out += static_cast<char>((value >> shift) & 0xFFU);
    }
}
void put_long(std::string& out, std::uint64_t value) {
    put(out, static_cast<std::uint32_t>(value >> 32U));
    put(out, static_cast<std::uint32_t>(value));
}
void put_text(std::string& out, std::string_view text) {
    put(out, static_cast<std::uint32_t>(text.size()));
    out += text;
}
std::string text_field(std::string_view text) {
    std::string out;
    put_text(out, text);
    return out;
}
void put_attributes(std::string& out, const SftpAttributes& attributes) {
    put(out, (attributes.size ? HasSize : 0U) | (attributes.owner ? HasOwner : 0U) |
                 (attributes.mode ? HasMode : 0U) | (attributes.times ? HasTimes : 0U));
    if (attributes.size) {
        put_long(out, *attributes.size);
    }
    if (attributes.owner) {
        put(out, attributes.owner->first);
        put(out, attributes.owner->second);
    }
    if (attributes.mode) {
        put(out, *attributes.mode);
    }
    if (attributes.times) {
        put(out, attributes.times->first);
        put(out, attributes.times->second);
    }
}

// Takes values from an answer. After one that is not complete, all are empty.
class Reader {
public:
    explicit Reader(std::string_view bytes) : rest_(bytes) {}

    std::uint32_t number() {
        std::uint32_t value = 0;
        for (const char each : take(4)) {
            value = (value << 8U) | static_cast<unsigned char>(each);
        }
        return value;
    }
    std::uint64_t long_number() {
        const std::uint64_t high = number();
        return (high << 32U) | number();
    }
    std::string_view text() { return take(number()); }
    SftpAttributes attributes() {
        SftpAttributes result;
        const std::uint32_t flags = number();
        if ((flags & HasSize) != 0) {
            result.size = long_number();
        }
        if ((flags & HasOwner) != 0) {
            const std::uint32_t user = number();
            result.owner = {user, number()};
        }
        if ((flags & HasMode) != 0) {
            result.mode = number();
        }
        if ((flags & HasTimes) != 0) {
            const std::uint32_t access = number();
            result.times = {access, number()};
        }
        if ((flags & has_more) != 0) {
            for (std::uint32_t count = number(); count > 0 && good_; --count) {
                text();
                text();
            }
        }
        return result;
    }
    bool good() const { return good_; }
    bool at_end() const { return rest_.empty(); }

private:
    std::string_view take(std::size_t count) {
        if (!good_ || count > rest_.size()) {
            good_ = false;
            return {};
        }
        const std::string_view result = rest_.substr(0, count);
        rest_.remove_prefix(count);
        return result;
    }
    std::string_view rest_;
    bool good_ = true;
};

std::unexpected<SftpError> broken() {
    return std::unexpected(SftpError{.code = SftpError::Broken, .message = {}});
}

SftpError error_of(std::string_view body) {
    Reader reader(body);
    SftpError error;
    error.code = reader.number();
    error.message = reader.text();
    if (!reader.good()) {
        error = {.code = SftpError::Broken, .message = {}};
    }
    return error;
}

// A name that is a path would lead out of the folder.
bool is_name(std::string_view name) {
    return !name.empty() && name != "." && name != ".." && !name.contains('/') &&
           !name.contains('\0');
}

} // namespace

// ---------------------------------------------------------------- packets

SftpResult<std::string> Sftp::packet() {
    std::array<char, 4> size{};
    if (lost_ || !channel_.receive(size)) {
        lost_ = true;
        return std::unexpected(SftpError{.code = SftpError::Lost, .message = {}});
    }
    const std::uint32_t length = Reader({size.data(), size.size()}).number();
    if (length == 0 || length > largest_packet) {
        lost_ = true; // Where the next one starts is not known.
        return broken();
    }
    std::string bytes(length, '\0');
    if (!channel_.receive(bytes)) {
        lost_ = true;
        return std::unexpected(SftpError{.code = SftpError::Lost, .message = {}});
    }
    return bytes;
}

std::uint32_t Sftp::request(std::uint8_t type, std::string_view body) {
    const std::uint32_t number = next_++;
    std::string bytes;
    bytes.reserve(body.size() + 9);
    put(bytes, static_cast<std::uint32_t>(body.size() + 5));
    bytes += static_cast<char>(type);
    put(bytes, number);
    bytes += body;
    if (!lost_ && !channel_.send(bytes)) {
        lost_ = true;
    }
    return number;
}

SftpResult<Sftp::Packet> Sftp::answer(std::uint32_t number) {
    if (auto known = early_.extract(number)) {
        return std::move(known.mapped());
    }
    while (true) {
        auto bytes = packet();
        if (!bytes) {
            return std::unexpected(bytes.error());
        }
        if (bytes->size() < 5) {
            lost_ = true;
            return broken();
        }
        const std::uint32_t whose = Reader(std::string_view(*bytes).substr(1)).number();
        Packet result{.type = static_cast<std::uint8_t>(bytes->front()), .body = bytes->substr(5)};
        if (whose == number) {
            return result;
        }
        // More of them than questions come only from a host that is broken.
        if (whose >= next_ || early_.size() > 4 * most_requests) {
            lost_ = true;
            return broken();
        }
        early_[whose] = std::move(result);
    }
}

SftpResult<void> Sftp::status(std::uint32_t number) {
    const auto got = answer(number);
    if (!got) {
        return std::unexpected(got.error());
    }
    if (got->type != Status) {
        return broken();
    }
    SftpError error = error_of(got->body);
    if (error.code != 0) {
        return std::unexpected(std::move(error));
    }
    return {};
}

SftpResult<SftpAttributes> Sftp::attributes(std::uint32_t number) {
    const auto got = answer(number);
    if (!got) {
        return std::unexpected(got.error());
    }
    if (got->type == Status) {
        return std::unexpected(error_of(got->body));
    }
    Reader reader(got->body);
    const SftpAttributes result = reader.attributes();
    if (got->type != Attributes || !reader.good()) {
        return broken();
    }
    return result;
}

SftpResult<Sftp::Handle> Sftp::handle(std::uint32_t number) {
    const auto got = answer(number);
    if (!got) {
        return std::unexpected(got.error());
    }
    if (got->type == Status) {
        return std::unexpected(error_of(got->body));
    }
    Reader reader(got->body);
    std::string result(reader.text());
    if (got->type != HandleIs || !reader.good()) {
        return broken();
    }
    return result;
}

SftpResult<void> Sftp::start() {
    std::string hello;
    put(hello, 5);
    hello += static_cast<char>(Init);
    put(hello, 3);
    if (!channel_.send(hello)) {
        lost_ = true;
    }
    const auto bytes = packet();
    if (!bytes) {
        return std::unexpected(bytes.error());
    }
    Reader reader(std::string_view(*bytes).substr(1));
    const std::uint32_t version = reader.number();
    if (bytes->front() != static_cast<char>(Version) || !reader.good() || version < 3) {
        lost_ = true;
        return broken();
    }
    while (reader.good() && !reader.at_end()) {
        std::string name(reader.text());
        const std::string_view value = reader.text();
        if (reader.good()) {
            extensions_[std::move(name)] = value;
        }
    }
    return {};
}

// ---------------------------------------------------------------- files

SftpResult<SftpAttributes> Sftp::stat(std::string_view path) {
    return attributes(request(Stat, text_field(path)));
}

SftpResult<SftpAttributes> Sftp::stat_handle(const Handle& handle) {
    return attributes(request(StatHandle, text_field(handle)));
}

SftpResult<std::vector<std::optional<SftpAttributes>>>
Sftp::stat_all(const std::vector<std::string>& paths) {
    std::vector<std::optional<SftpAttributes>> all;
    all.reserve(paths.size());
    std::deque<std::uint32_t> numbers;
    std::size_t next = 0;
    while (all.size() < paths.size()) {
        while (next < paths.size() && numbers.size() < most_requests) {
            numbers.push_back(request(Stat, text_field(paths[next++])));
        }
        auto one = attributes(numbers.front());
        numbers.pop_front();
        if (!one && (one.error().code == SftpError::Lost || lost_)) {
            return std::unexpected(one.error());
        }
        all.push_back(one ? std::optional(*one) : std::nullopt);
    }
    return all;
}

SftpResult<std::string> Sftp::real_path(std::string_view path) {
    const auto got = answer(request(RealPath, text_field(path)));
    if (!got) {
        return std::unexpected(got.error());
    }
    if (got->type == Status) {
        return std::unexpected(error_of(got->body));
    }
    Reader reader(got->body);
    const std::uint32_t count = reader.number();
    std::string result(reader.text());
    if (got->type != Name || count != 1 || !reader.good() || !result.starts_with('/')) {
        return broken();
    }
    return result;
}

SftpResult<std::vector<SftpResult<std::vector<Sftp::Entry>>>>
Sftp::list(const std::vector<std::string>& folders) {
    // All folders go one step at a time, so that many need no more time than the longest one.
    struct Folder {
        std::uint32_t number = 0;
        Handle handle;
        std::vector<std::uint32_t> reads;
        bool done = false;
    };
    std::vector<Folder> open;
    open.reserve(folders.size());
    for (const std::string& folder : folders) {
        open.push_back(
            {.number = request(OpenFolder, text_field(folder)), .handle = {}, .reads = {}});
    }
    std::vector<SftpResult<std::vector<Entry>>> results(folders.size());
    for (std::size_t i = 0; i < open.size(); ++i) {
        auto got = handle(open[i].number);
        if (got) {
            open[i].handle = std::move(*got);
        } else {
            results[i] = std::unexpected(got.error());
            open[i].done = true;
        }
    }
    std::size_t entries = 0;
    while (!lost_ && !std::ranges::all_of(open, &Folder::done)) {
        for (Folder& folder : open) {
            folder.reads.clear();
            for (int i = 0; i < 2 && !folder.done; ++i) { // the second one is mostly the end
                folder.reads.push_back(request(ReadFolder, text_field(folder.handle)));
            }
        }
        for (std::size_t i = 0; i < open.size(); ++i) {
            for (const std::uint32_t number : open[i].reads) {
                const auto got = answer(number);
                if (open[i].done) {
                    continue;
                }
                if (!got) {
                    results[i] = std::unexpected(got.error());
                    open[i].done = true;
                    continue;
                }
                if (got->type == Status) {
                    SftpError error = error_of(got->body);
                    if (error.code != end_of_file) {
                        results[i] = std::unexpected(std::move(error));
                    }
                    open[i].done = true;
                    continue;
                }
                Reader reader(got->body);
                const std::uint32_t count = got->type == Name ? reader.number() : 0;
                for (std::uint32_t each = 0; each < count && reader.good(); ++each) {
                    Entry entry;
                    entry.name = reader.text();
                    entry.line = reader.text();
                    entry.attributes = reader.attributes();
                    if (reader.good() && is_name(entry.name)) {
                        results[i]->push_back(std::move(entry));
                        ++entries;
                    }
                }
                if (count == 0 || !reader.good()) {
                    results[i] = broken();
                    open[i].done = true;
                } else if (entries > most_entries) {
                    open[i].done = true;
                }
            }
        }
    }
    std::vector<std::uint32_t> closes;
    for (const Folder& folder : open) {
        if (!folder.handle.empty()) {
            closes.push_back(request(CloseHandle, text_field(folder.handle)));
        }
    }
    for (const std::uint32_t number : closes) {
        std::ignore = status(number);
    }
    if (lost_) {
        return std::unexpected(SftpError{.code = SftpError::Lost, .message = {}});
    }
    return results;
}

SftpResult<Sftp::Handle> Sftp::open(std::string_view path, std::uint32_t how,
                                    std::optional<std::uint32_t> mode) {
    std::string body = text_field(path);
    put(body, how);
    put_attributes(body, {.size = {}, .owner = {}, .mode = mode, .times = {}});
    return handle(request(OpenFile, body));
}

SftpResult<void> Sftp::close(const Handle& handle) {
    return status(request(CloseHandle, text_field(handle)));
}

SftpResult<void> Sftp::read(const Handle& handle, std::uint64_t from, std::uint64_t most,
                            const std::function<bool(std::string_view)>& sink) {
    struct Part {
        std::uint32_t number;
        std::uint64_t offset;
        std::uint32_t size;
    };
    const auto ask = [&](std::uint64_t offset, std::uint32_t size) {
        std::string body = text_field(handle);
        put_long(body, offset);
        put(body, size);
        return Part{.number = request(ReadPart, body), .offset = offset, .size = size};
    };
    std::deque<Part> parts;
    const std::uint64_t end = most > UINT64_MAX - from ? UINT64_MAX : from + most;
    std::uint64_t next = from;
    std::size_t window = 4; // A small file needs few.
    std::optional<SftpError> error;
    bool stopped = false;
    while (true) {
        while (!stopped && next < end && parts.size() < window) {
            const auto size = static_cast<std::uint32_t>(std::min<std::uint64_t>(part, end - next));
            parts.push_back(ask(next, size));
            next += size;
        }
        if (parts.empty()) {
            break;
        }
        window = std::min(window + 2, most_requests);
        const Part now = parts.front();
        parts.pop_front();
        const auto got = answer(now.number);
        if (!got) {
            return std::unexpected(got.error());
        }
        if (stopped) {
            continue; // Its answer had to come, but nobody needs it.
        }
        if (got->type == Status) {
            SftpError why = error_of(got->body);
            if (why.code != end_of_file) {
                error = std::move(why);
            }
            stopped = true;
            continue;
        }
        Reader reader(got->body);
        const std::string_view bytes = reader.text();
        if (got->type != Data || !reader.good() || bytes.empty() || bytes.size() > now.size) {
            error = broken().error();
            stopped = true;
            continue;
        }
        if (!sink(bytes)) {
            stopped = true;
        } else if (bytes.size() < now.size) { // The rest comes before all others.
            const auto size = static_cast<std::uint32_t>(bytes.size());
            parts.push_front(ask(now.offset + size, now.size - size));
        }
    }
    if (error) {
        return std::unexpected(*error);
    }
    return {};
}

SftpResult<void> Sftp::write(const Handle& handle, std::uint64_t at, std::string_view bytes) {
    SftpResult<void> result;
    while (!bytes.empty()) {
        const std::string_view now = bytes.substr(0, part);
        bytes.remove_prefix(now.size());
        std::string body = text_field(handle);
        put_long(body, at);
        put_text(body, now);
        at += now.size();
        writes_.push_back(request(WritePart, body));
        if (writes_.size() >= most_requests) {
            result = status(writes_.front());
            writes_.pop_front();
            if (!result) {
                std::ignore = flush();
                return result;
            }
        }
    }
    return result;
}

SftpResult<void> Sftp::flush() {
    SftpResult<void> result;
    for (const std::uint32_t number : std::exchange(writes_, {})) {
        if (auto one = status(number); !one && result) {
            result = std::move(one);
        }
    }
    return result;
}

SftpResult<void> Sftp::set(const Handle& handle, const SftpAttributes& attributes) {
    std::string body = text_field(handle);
    put_attributes(body, attributes);
    return status(request(SetStatHandle, body));
}

SftpResult<void> Sftp::sync(const Handle& handle) {
    if (!has("fsync@openssh.com")) {
        return {};
    }
    return status(request(Extended, text_field("fsync@openssh.com") + text_field(handle)));
}

SftpResult<void> Sftp::copy(const Handle& from, const Handle& to) {
    std::string body = text_field("copy-data") + text_field(from);
    put_long(body, 0);
    put_long(body, 0); // all of it
    body += text_field(to);
    put_long(body, 0);
    return status(request(Extended, body));
}

SftpResult<void> Sftp::remove(std::string_view path) {
    return status(request(Remove, text_field(path)));
}

SftpResult<void> Sftp::rename(std::string_view from, std::string_view to) {
    return status(request(Rename, text_field(from) + text_field(to)));
}

SftpResult<void> Sftp::replace(std::string_view from, std::string_view to) {
    if (!has("posix-rename@openssh.com")) {
        return std::unexpected(SftpError{.code = SftpError::Unsupported, .message = {}});
    }
    return status(request(Extended, text_field("posix-rename@openssh.com") + text_field(from) +
                                        text_field(to)));
}

} // namespace ord
