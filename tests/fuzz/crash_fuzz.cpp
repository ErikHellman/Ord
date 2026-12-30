// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/crash_report.h"
#include "core/usage.h"
#include "core/vaka.h"
#include "fuzz.h"

// The file of a crash, and the queue of what waits to be sent
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::string bytes(reinterpret_cast<const char*>(data), size); // NOLINT
    for (const std::string& file : {bytes, "ord-crash 1\nsignal 11\n" + bytes}) {
        if (const auto report = ord::read_crash_report(file)) {
            const std::string item = ord::crash_item({}, *report, "event");
            fuzz::check(!item.contains('\n') && item.ends_with('}'));
            fuzz::check(!ord::ended_session_item({}, *report).empty());
        }
    }
    ord::VakaQueue queue;
    queue.decode(bytes);
    queue.decode("10:ord-vaka 1" + bytes);
    ord::VakaQueue again;
    again.decode(queue.encode());
    fuzz::check(again.size() == queue.size());
    if (const auto query = ord::reportable_query(bytes)) {
        fuzz::check(!query->contains('/') && !query->contains('@') && query->size() <= 400);
    }
    return 0;
}
