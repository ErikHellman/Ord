// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/vaka.h"

#include "core/fields.h"
#include "core/json_out.h"

#include <algorithm>
#include <format>

namespace ord {
namespace {

constexpr std::string_view signature = "ord-vaka 1";

VakaTime seconds(std::int64_t since_1970) {
    // A damaged file can have any number.
    constexpr std::int64_t last = 253'402'300'799; // the year 9999
    return VakaTime(std::chrono::seconds(std::clamp<std::int64_t>(since_1970, 0, last)));
}

class Object {
public:
    Object& text(std::string_view name, std::string_view value) {
        return raw(name, json_string(value));
    }
    Object& raw(std::string_view name, std::string_view json) {
        out_ += out_.size() > 1 ? "," : "";
        out_ += json_string(name) + ":";
        out_ += json;
        return *this;
    }
    Object& time(std::string_view name, VakaTime value) {
        return text(name, std::format("{:%FT%TZ}", value));
    }
    std::string end() const { return out_ + "}"; }

private:
    std::string out_ = "{";
};

Object item(const VakaSource& source, std::string_view type) {
    Object object;
    object.text("type", type)
        .text("platform", "linux")
        .text("release", source.release)
        .text("environment", source.environment)
        .text("anon_id", source.install);
    return object;
}

std::string device(const VakaSource& source) {
    Object object;
    object.text("os_name", source.system.empty() ? "Linux" : source.system);
    if (!source.system_version.empty()) {
        object.text("os_version", source.system_version);
    }
    return object.text("app_version", source.release).end();
}

std::string hex(std::uint64_t number) {
    return std::format("0x{:016x}", number);
}

const CrashReport::Image* image_of(const CrashReport& report, std::uint64_t address) {
    const auto found = std::ranges::find_if(report.images, [address](const auto& image) {
        return address >= image.base && address - image.base < image.size;
    });
    return found != report.images.end() ? std::to_address(found) : nullptr;
}

std::string list(const std::vector<std::string>& parts) {
    std::string out = "[";
    for (const std::string& part : parts) {
        out += (out.size() > 1 ? "," : "") + part;
    }
    return out + "]";
}

} // namespace

std::string event_item(const VakaSource& source, std::string_view name, std::string_view values,
                       VakaTime time) {
    return item(source, "event")
        .text("session_id", source.session)
        .time("timestamp", time)
        .text("name", name)
        .raw("props", values)
        .raw("device", device(source))
        .end();
}

std::string session_item(const VakaSource& source, std::string_view status, VakaTime started,
                         VakaTime now) {
    const auto length = std::max(now - started, std::chrono::milliseconds(0));
    return item(source, "session")
        .text("session_id", source.session)
        .text("status", status)
        .time("started", started)
        .time("timestamp", now)
        .raw("duration_ms", std::to_string(length.count()))
        .raw("device", device(source))
        .end();
}

std::string ended_session_item(const VakaSource& source, const CrashReport& report) {
    VakaSource then = source;
    then.release = report.release;
    then.session = report.session;
    return session_item(then, report.freeze ? "abnormal" : "crashed", seconds(report.started),
                        seconds(report.time));
}

std::string crash_item(const VakaSource& source, const CrashReport& report,
                       std::string_view event) {
    std::vector<std::string> frames;
    for (const std::uint64_t address : report.frames) {
        Object frame;
        frame.text("instruction_addr", hex(address));
        const CrashReport::Image* const image = image_of(report, address);
        if (image != nullptr) {
            frame.text("package", image->name);
        }
        frame.raw("in_app", image != nullptr && image->name == "ord" ? "true" : "false");
        frames.push_back(frame.end());
    }
    std::vector<std::string> images;
    images.reserve(report.images.size());
    for (const CrashReport::Image& image : report.images) {
        images.push_back(Object()
                             .text("type", "elf")
                             .text("code_id", image.code_id)
                             .text("code_file", image.name)
                             .text("image_addr", hex(image.base))
                             .raw("image_size", std::to_string(image.size))
                             .end());
    }
    const std::string exception =
        Object()
            .text("type", report.freeze ? "AppHang" : signal_name(report.signal))
            .text("value", report.freeze ? std::format("Application not responding for {} ms",
                                                       report.milliseconds)
                                         : std::string(signal_text(report.signal)))
            .raw("stacktrace", list(frames))
            .end();
    Object tags;
    tags.text("mechanism", report.freeze ? "hang" : "signal");
    for (const auto& [name, value] : source.tags) {
        tags.text(name, value);
    }
    VakaSource then = source;
    then.release = report.release;
    return item(then, "error")
        .text("session_id", report.session)
        .text("event_id", event)
        .time("timestamp", seconds(report.time))
        .text("level", report.freeze ? "error" : "fatal")
        .raw("fatal", report.freeze ? "false" : "true")
        .raw("handled", "false")
        .raw("exceptions", "[" + exception + "]")
        .raw("debug_images", list(images))
        .raw("tags", tags.end())
        .raw("device", device(then))
        .end();
}

std::string vaka_batch(std::span<const VakaItem> items) {
    std::string out = R"({"sdk":{"name":"ord","version":"1"},"items":[)";
    for (std::size_t i = 0; i < items.size(); ++i) {
        out += (i > 0 ? "," : "") + items[i].json;
    }
    return out + "]}";
}

void VakaQueue::add(VakaItem::Kind kind, std::string json) {
    if (json.size() > most_bytes) {
        return;
    }
    bytes_ += json.size();
    items_.push_back({.id = next_++, .kind = kind, .json = std::move(json)});
    while (bytes_ > most_bytes) {
        bytes_ -= items_.front().json.size();
        items_.pop_front();
    }
}

std::vector<VakaItem> VakaQueue::batch(std::size_t most) const {
    const auto count = static_cast<std::ptrdiff_t>(std::min(most, items_.size()));
    return {items_.begin(), items_.begin() + count};
}

void VakaQueue::remove(std::span<const VakaItem> items) {
    std::erase_if(items_, [&](const VakaItem& item) {
        const bool goes = std::ranges::contains(items, item.id, &VakaItem::id);
        bytes_ -= goes ? item.json.size() : 0;
        return goes;
    });
}

void VakaQueue::drop(VakaItem::Kind kind) {
    std::erase_if(items_, [&](const VakaItem& item) {
        bytes_ -= item.kind == kind ? item.json.size() : 0;
        return item.kind == kind;
    });
}

std::string VakaQueue::encode() const {
    std::string out;
    put_field(out, signature);
    for (const VakaItem& item : items_) {
        put_field(out, item.kind == VakaItem::Kind::Crash ? "crash" : "usage");
        put_field(out, item.json);
    }
    return out;
}

void VakaQueue::decode(std::string_view bytes) {
    FieldReader reader(bytes);
    if (reader.field() != signature) {
        return;
    }
    while (reader.valid && !reader.at_end()) {
        const std::string_view kind = reader.field();
        const std::string_view json = reader.field();
        if (reader.valid && (kind == "crash" || kind == "usage") && json.starts_with('{') &&
            json.ends_with('}')) {
            add(kind == "crash" ? VakaItem::Kind::Crash : VakaItem::Kind::Usage, std::string(json));
        }
    }
}

VakaAnswer vaka_answer(int status) {
    if (status >= 200 && status < 300) {
        return VakaAnswer::Taken;
    }
    switch (status) {
    case 401:
        return VakaAnswer::Stop;
    case 413:
        return VakaAnswer::Split;
    case 408:
    case 429:
        return VakaAnswer::Later;
    default:
        return status >= 300 && status < 500 ? VakaAnswer::Refused : VakaAnswer::Later;
    }
}

std::chrono::seconds vaka_pause(int failures) {
    return std::chrono::seconds(
        std::min(300U, 60U << static_cast<unsigned>(std::clamp(failures - 1, 0, 3))));
}

} // namespace ord
