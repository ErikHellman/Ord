// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "program.h"

#include "reader.h"

#include <cxxabi.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <memory>
#include <utility>

#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define ORD_SANITIZED 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
#define ORD_SANITIZED 1
#endif
#endif
#ifndef ORD_SANITIZED
#define ORD_SANITIZED 0
#endif

namespace ord {
namespace program {

bool Maker::add(std::string_view name, Program::Symbol symbol) {
    name = name.substr(0, longest_name);
    if (name.empty()) {
        return true;
    }
    if (program_.symbols.size() >= most_symbols ||
        program_.names.size() + name.size() > largest_table) {
        program_.more = true;
        return false;
    }
    symbol.name = {.begin = static_cast<std::uint32_t>(program_.names.size()),
                   .size = static_cast<std::uint32_t>(name.size())};
    if (symbol.offset >= file_size_) {
        symbol.offset = Program::none;
    }
    program_.names += name;
    program_.symbols.push_back(symbol);
    return true;
}

void Maker::need(std::string_view library) {
    if (!library.empty() && program_.libraries.size() < 10'000 &&
        !std::ranges::contains(program_.libraries, library)) {
        program_.libraries.emplace_back(library);
    }
}

namespace {

bool read_part(const Part& part, Program& program, Maker& maker) {
    return read_elf(part, program, maker) || read_mach(part, program, maker) ||
           read_pe(part, program, maker) || read_coff(part, program, maker);
}

// Several object files one after another, each with a head of 60 bytes
bool read_library(const Part& file, Program& program, Maker& maker) {
    if (file.bytes(0, 8, false).text(0) != "!<arch>\n") {
        return false;
    }
    program.type = Program::Type::StaticLibrary;
    std::uint64_t at = 8;
    while (at + 60 <= file.size && !file.stop.stop_requested() && !program.more) {
        const Bytes head = file.bytes(at, 60, false);
        const std::string_view digits = head.text(48, 10);
        std::uint64_t size = 0;
        for (const char c : digits) {
            if (c < '0' || c > '9') {
                break;
            }
            size = (size * 10) + static_cast<std::uint64_t>(c - '0');
        }
        std::uint64_t begin = at + 60;
        if (head.text(58, 2) != "`\n" || size > file.size - begin) {
            break;
        }
        const std::uint64_t next = begin + size + (size % 2);
        if (head.text(0, 3) == "#1/") { // the name of the file is before its content
            const std::string name(head.text(3, 13));
            const std::uint64_t length = std::strtoull(name.c_str(), nullptr, 10);
            begin += std::min(length, size);
            size -= std::min(length, size);
        }
        const std::string before = program.processor;
        read_part({.read = file.read, .begin = begin, .size = size, .stop = file.stop}, program,
                  maker);
        program.type = Program::Type::StaticLibrary;
        if (program.processor.empty()) {
            program.processor = before;
        }
        at = next;
    }
    program.format = program.format.empty() ? "ar" : program.format;
    return true;
}

// Mach-O for several processors
struct Slice {
    std::uint64_t begin;
    std::uint64_t size;
    std::string processor;
};
std::vector<Slice> slices_of(const Part& file) {
    const Bytes head = file.bytes(0, 8, true);
    const bool wide = head.u32(0) == 0xCAFEBABF;
    const std::uint32_t count = head.u32(4);
    if ((head.u32(0) != 0xCAFEBABE && !wide) || count == 0 || count > 30) { // or a class of Java
        return {};
    }
    std::vector<Slice> slices;
    const std::uint64_t each = wide ? 32 : 20;
    const Bytes table = file.bytes(8, count * each, true);
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::uint64_t at = i * each;
        const std::uint64_t begin = table.word(at + 8, wide);
        const std::uint64_t size = table.word(at + (wide ? 16 : 12), wide);
        if (begin >= file.size || size > file.size - begin) {
            return {};
        }
        slices.push_back({.begin = begin,
                          .size = size,
                          .processor = mach_processor(table.u32(at), table.u32(at + 4))});
    }
    return slices;
}

} // namespace
} // namespace program

bool is_program(std::string_view first) {
    using namespace std::string_view_literals;
    static constexpr std::array signatures{"\x7F"
                                           "ELF"sv,
                                           "\xFE\xED\xFA\xCE"sv,
                                           "\xFE\xED\xFA\xCF"sv,
                                           "\xCE\xFA\xED\xFE"sv,
                                           "\xCF\xFA\xED\xFE"sv,
                                           "!<arch>\n"sv};
    if (std::ranges::any_of(signatures,
                            [first](std::string_view each) { return first.starts_with(each); })) {
        return true;
    }
    const program::Bytes bytes(std::string(first.substr(0, 64)), true);
    const std::uint32_t magic = bytes.u32(0);
    if ((magic == 0xCAFEBABE || magic == 0xCAFEBABF) && bytes.u32(4) > 0 && bytes.u32(4) <= 30) {
        return true;
    }
    // The other readers look closer.
    return first.starts_with("MZ") || first.starts_with("\x64\x86"sv) ||
           first.starts_with("\x4C\x01"sv) || first.starts_with("\x64\xAA"sv);
}

std::optional<Program> read_program(const ReadBytes& read, std::uint64_t size, std::size_t chosen,
                                    const std::stop_token& stop) {
    const program::Part file{.read = read, .begin = 0, .size = size, .stop = stop};
    Program result;
    program::Maker maker(result, size);
    bool found = false;
    if (const auto slices = program::slices_of(file); !slices.empty()) {
        for (const auto& slice : slices) {
            result.processors.push_back(slice.processor);
        }
        result.chosen = std::min(chosen, slices.size() - 1);
        const auto& slice = slices[result.chosen];
        const program::Part part{
            .read = read, .begin = slice.begin, .size = slice.size, .stop = stop};
        found =
            program::read_library(part, result, maker) || program::read_part(part, result, maker);
        result.processor = slice.processor;
    } else {
        found =
            program::read_library(file, result, maker) || program::read_part(file, result, maker);
    }
    return found && !stop.stop_requested() ? std::optional(std::move(result)) : std::nullopt;
}

std::optional<Program> read_program(const std::filesystem::path& file, std::size_t chosen,
                                    const std::stop_token& stop) {
    const int fd = open(file.c_str(), O_RDONLY | O_CLOEXEC); // NOLINT(*-vararg)
    if (fd < 0) {
        return std::nullopt;
    }
    struct stat about{};
    const std::uint64_t size =
        fstat(fd, &about) == 0 ? static_cast<std::uint64_t>(about.st_size) : 0;
    const ReadBytes read = [fd](std::uint64_t offset, std::size_t length) {
        std::string bytes;
        bytes.resize_and_overwrite(length, [&](char* to, std::size_t most) {
            std::size_t done = 0;
            while (done < most) {
                const ssize_t now =
                    pread(fd, to + done, most - done, static_cast<off_t>(offset + done));
                if (now <= 0 && (now == 0 || errno != EINTR)) {
                    break;
                }
                done += static_cast<std::size_t>(std::max<ssize_t>(now, 0));
            }
            return done;
        });
        return bytes;
    };
    auto result = read_program(read, size, chosen, stop);
    close(fd);
    if (result) {
        make_readable(*result, stop);
    }
    return result;
}

// ---------------------------------------------------------------- readable names

namespace {

constexpr std::size_t longest_readable = 16'384;
constexpr rlim_t most_memory = rlim_t{1} << 30U; // more than the process has when it begins
constexpr rlim_t most_seconds = 20;
constexpr bool sanitized = ORD_SANITIZED != 0;

// Older Rust ends each name with a number, and writes signs as words.
std::string without_marks_of_rust(std::string name) {
    if (const std::size_t end = name.rfind("::h");
        end != std::string::npos && name.size() - end == 19 &&
        name.find_first_not_of("0123456789abcdef", end + 3) == std::string::npos) {
        name.resize(end);
        static constexpr std::array<std::pair<std::string_view, std::string_view>, 11> words{{
            {"$LT$", "<"},
            {"$GT$", ">"},
            {"$RF$", "&"},
            {"$BP$", "*"},
            {"$LP$", "("},
            {"$RP$", ")"},
            {"$C$", ","},
            {"$u20$", " "},
            {"$u7b$", "{"},
            {"$u7d$", "}"},
            {"..", "::"},
        }};
        for (std::size_t at = name.find("_$"); at != std::string::npos; at = name.find("_$", at)) {
            if (at == 0 || name[at - 1] == ':') { // no name begins with a sign
                name.erase(at, 1);
            } else {
                ++at;
            }
        }
        for (const auto& [from, to] : words) {
            for (std::size_t at = name.find(from); at != std::string::npos;
                 at = name.find(from, at + to.size())) {
                name.replace(at, from.size(), to);
            }
        }
    }
    return name;
}

bool is_decorated(std::string_view name) {
    return name.starts_with("_Z") || name.starts_with("__Z") || name.starts_with("___Z");
}

void write_all(int to, const std::string& bytes) {
    std::size_t done = 0;
    while (done < bytes.size()) {
        const ssize_t now = write(to, bytes.data() + done, bytes.size() - done);
        if (now < 0 && errno != EINTR) {
            _exit(1);
        }
        done += static_cast<std::size_t>(std::max<ssize_t>(now, 0));
    }
}

// Runs in the other process. Writes the length and the text for each name with a decoration.
[[noreturn]] void decode_names(const Program& program, int to) {
    prctl(PR_SET_PDEATHSIG, SIGKILL); // NOLINT(*-vararg)
    const rlimit seconds{.rlim_cur = most_seconds, .rlim_max = most_seconds};
    setrlimit(RLIMIT_CPU, &seconds);
    const rlimit none{.rlim_cur = 0, .rlim_max = 0};
    setrlimit(RLIMIT_CORE, &none);
    if constexpr (!sanitized) { // which reserves much more
        rlim_t used = 0;        // the memory of the editor, which this process has only for reading
        if (const int about = open("/proc/self/statm", O_RDONLY | O_CLOEXEC);
            about >= 0) { // NOLINT
            std::array<char, 64> text{};
            if (read(about, text.data(), text.size() - 1) > 0) {
                used = std::strtoull(text.data(), nullptr, 10) *
                       static_cast<rlim_t>(sysconf(_SC_PAGESIZE));
            }
            close(about);
        }
        const rlimit memory{.rlim_cur = used + most_memory, .rlim_max = used + most_memory};
        setrlimit(RLIMIT_AS, &memory);
    }
    std::string out;
    for (const Program::Symbol& symbol : program.symbols) {
        const std::string_view raw = program.text(symbol.name);
        if (!is_decorated(raw)) {
            continue;
        }
        const std::string name(raw.substr(raw.find('Z') - 1));
        int state = 0;
        const std::unique_ptr<char, decltype(std::free)*> decoded(
            abi::__cxa_demangle(name.c_str(), nullptr, nullptr, &state), std::free);
        std::string text;
        if (decoded != nullptr) {
            text = decoded.get();
            text = text.size() > longest_readable ? std::string()
                                                  : without_marks_of_rust(std::move(text));
        }
        const auto size = static_cast<std::uint32_t>(text.size());
        for (unsigned shift = 0; shift < 32; shift += 8) {
            out += static_cast<char>((size >> shift) & 0xFFU);
        }
        out += text;
        if (out.size() > 60'000) {
            write_all(to, out);
            out.clear();
        }
    }
    write_all(to, out);
    _exit(0);
}

} // namespace

void make_readable(Program& program, const std::stop_token& stop) {
    if (std::ranges::none_of(program.symbols, [&](const Program::Symbol& symbol) {
            return is_decorated(program.text(symbol.name));
        })) {
        return;
    }
    std::array<int, 2> ends{};
    if (pipe2(ends.data(), O_CLOEXEC) != 0) {
        return;
    }
    const pid_t child = fork();
    if (child == 0) {
        close(ends[0]);
        decode_names(program, ends[1]);
    }
    close(ends[1]);
    std::string all;
    if (child > 0) {
        std::array<char, 65'536> part{};
        pollfd wait{.fd = ends[0], .events = POLLIN, .revents = 0};
        while (!stop.stop_requested() && all.size() < program::largest_table) {
            if (poll(&wait, 1, 100) == 0) {
                continue;
            }
            const ssize_t now = read(ends[0], part.data(), part.size());
            if (now == 0 || (now < 0 && errno != EINTR)) {
                break;
            }
            all.append(part.data(), static_cast<std::size_t>(std::max<ssize_t>(now, 0)));
        }
        kill(child, SIGKILL);
        waitpid(child, nullptr, 0);
    }
    close(ends[0]);

    const program::Bytes texts(std::move(all), false);
    std::uint64_t at = 0;
    for (Program::Symbol& symbol : program.symbols) {
        if (!is_decorated(program.text(symbol.name))) {
            continue;
        }
        const std::uint32_t size = texts.u32(at);
        if (!texts.has(at, std::uint64_t{size} + 4)) {
            return; // the other process ended early
        }
        if (size > 0 && program.names.size() + size <= ~std::uint32_t{0}) {
            symbol.raw = std::exchange(
                symbol.name,
                {.begin = static_cast<std::uint32_t>(program.names.size()), .size = size});
            program.names += texts.text(at + 4, size);
        }
        at += size + 4;
    }
}

} // namespace ord
