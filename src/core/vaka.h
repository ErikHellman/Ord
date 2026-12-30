// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/crash_report.h"

#include <chrono>
#include <cstdint>
#include <deque>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ord {

// What goes to Vaka (https://vaka.hellman.cloud/docs/ingest.md), as JSON. Nothing here sends it.
struct VakaItem {
    enum class Kind : std::uint8_t { Crash, Usage }; // each has a switch in the settings
    std::uint64_t id = 0;                            // in the queue
    Kind kind = Kind::Usage;
    std::string json;
};

// The same in all items
struct VakaSource {
    std::string release;     // the version of Ord
    std::string environment; // production, development or debug
    std::string install;     // the random ID
    std::string session;
    std::string system;                                    // "Fedora Linux"
    std::string system_version;                            // "45", or empty
    std::vector<std::pair<std::string, std::string>> tags; // for crashes: desktop, Qt and so on
};

using VakaTime = std::chrono::sys_time<std::chrono::milliseconds>;

// `values` is from usage_values().
std::string event_item(const VakaSource& source, std::string_view name, std::string_view values,
                       VakaTime time);
// The status is "ok" at the start, and then "exited", "crashed" or "abnormal".
std::string session_item(const VakaSource& source, std::string_view status, VakaTime started,
                         VakaTime now);
// `event` is a UUID.
std::string crash_item(const VakaSource& source, const CrashReport& report, std::string_view event);
// That session has ended, so this goes with it.
std::string ended_session_item(const VakaSource& source, const CrashReport& report);

// The body of a request
std::string vaka_batch(std::span<const VakaItem> items);

// What waits to be sent. The oldest ones go if there is too much.
class VakaQueue {
public:
    static constexpr std::size_t most_bytes = 1'000'000;
    static constexpr std::size_t most_in_batch = 200;

    void add(VakaItem::Kind kind, std::string json);
    // The oldest ones. They stay until remove().
    std::vector<VakaItem> batch(std::size_t most = most_in_batch) const;
    void remove(std::span<const VakaItem> items);
    void drop(VakaItem::Kind kind);
    bool empty() const { return items_.empty(); }
    std::size_t size() const { return items_.size(); }

    // For a file. A damaged one gives what can be read.
    std::string encode() const;
    void decode(std::string_view bytes);

private:
    std::deque<VakaItem> items_;
    std::size_t bytes_ = 0;
    std::uint64_t next_ = 1;
};

// What to do after an answer of the server, or after none with the status 0
enum class VakaAnswer : std::uint8_t {
    Taken,
    Refused, // It will never take these.
    Stop,    // The key is wrong. Nothing more until the next launch.
    Split,   // too many at a time
    Later,
};
VakaAnswer vaka_answer(int status);
// Before the next try, after this number of failures: from one minute to five
std::chrono::seconds vaka_pause(int failures);

} // namespace ord
