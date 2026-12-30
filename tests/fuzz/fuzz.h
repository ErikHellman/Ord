// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <source_location>
#include <string>
#include <string_view>

// libFuzzer calls this with many inputs. A target ends the process if something is wrong.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

namespace fuzz {

inline void check(bool right, std::source_location place = std::source_location::current()) {
    if (!right) {
        std::fprintf(stderr, "Wrong result: %s:%u\n", place.file_name(), place.line());
        std::abort();
    }
}

// Takes values from the input. Gives zeros after its end.
class Input {
public:
    Input(const std::uint8_t* data, std::size_t size)
        : rest_(reinterpret_cast<const char*>(data), size) {}

    std::uint8_t byte() {
        if (rest_.empty()) {
            return 0;
        }
        const auto value = static_cast<std::uint8_t>(rest_.front());
        rest_.remove_prefix(1);
        return value;
    }
    // From 0 to most
    std::size_t number(std::size_t most) {
        const std::size_t value =
            (std::size_t{byte()} << 16U) | (std::size_t{byte()} << 8U) | byte();
        return value % (most + 1);
    }
    std::string_view bytes(std::size_t most) {
        const std::string_view part = rest_.substr(0, most);
        rest_.remove_prefix(part.size());
        return part;
    }
    std::string_view rest() const { return rest_; }
    bool empty() const { return rest_.empty(); }

private:
    std::string_view rest_;
};

// A folder for this process, which is removed at the end.
class Folder {
public:
    Folder() {
        std::string name = (std::filesystem::temp_directory_path() / "ord-fuzz-XXXXXX").string();
        check(mkdtemp(name.data()) != nullptr);
        path_ = name;
    }
    ~Folder() {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
    }
    Folder(const Folder&) = delete;
    Folder& operator=(const Folder&) = delete;

    const std::filesystem::path& path() const { return path_; }
    void write(std::string_view name, std::string_view content) const {
        std::ofstream(path_ / name, std::ios::binary)
            .write(content.data(), static_cast<std::streamsize>(content.size()));
    }

private:
    std::filesystem::path path_;
};

} // namespace fuzz
