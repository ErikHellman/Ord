// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/office.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <utility>
#include <vector>

namespace ord {
namespace {

using namespace std::string_view_literals;

constexpr std::chrono::minutes longest{3};

OfficeTools& tools() {
    static OfficeTools all;
    return all;
}

} // namespace

std::string_view office_app(const std::filesystem::path& file, std::string_view first) {
    static constexpr std::array<std::pair<std::string_view, std::string_view>, 33> names{{
        {".docx", "Word"},       {".docm", "Word"},       {".dotx", "Word"},
        {".dotm", "Word"},       {".doc", "Word"},        {".dot", "Word"},
        {".xlsx", "Excel"},      {".xlsm", "Excel"},      {".xltx", "Excel"},
        {".xltm", "Excel"},      {".xls", "Excel"},       {".xlt", "Excel"},
        {".pptx", "PowerPoint"}, {".pptm", "PowerPoint"}, {".ppsx", "PowerPoint"},
        {".ppsm", "PowerPoint"}, {".potx", "PowerPoint"}, {".potm", "PowerPoint"},
        {".ppt", "PowerPoint"},  {".pps", "PowerPoint"},  {".pot", "PowerPoint"},
        {".pages", "Pages"},     {".numbers", "Numbers"}, {".key", "Keynote"},
        {".odt", "Writer"},      {".ott", "Writer"},      {".ods", "Calc"},
        {".ots", "Calc"},        {".odp", "Impress"},     {".otp", "Impress"},
        {".odg", "Draw"},        {".otg", "Draw"},        {".xlsb", "Excel"},
    }};
    if (!first.starts_with("PK\3\4") && !first.starts_with("\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1"sv)) {
        return {};
    }
    std::string ending = file.extension().string();
    std::ranges::transform(ending, ending.begin(), [](char each) {
        return each >= 'A' && each <= 'Z' ? static_cast<char>(each + ('a' - 'A')) : each;
    });
    const auto found =
        std::ranges::find(names, ending, &std::pair<std::string_view, std::string_view>::first);
    return found != names.end() ? found->second : std::string_view();
}

std::filesystem::path find_libreoffice() {
    const auto has_library = [](const std::filesystem::path& folder) {
        std::error_code error;
        return std::filesystem::exists(folder / "libsofficeapp.so", error) ||
               std::filesystem::exists(folder / "libmergedlo.so", error);
    };
    for (const char* program :
         {"/usr/bin/soffice", "/usr/bin/libreoffice", "/usr/local/bin/soffice"}) {
        std::error_code error;
        const auto folder = std::filesystem::canonical(program, error).parent_path();
        if (!error && has_library(folder)) {
            return folder;
        }
    }
    for (const char* folder : {"/usr/lib/libreoffice/program", "/usr/lib64/libreoffice/program"}) {
        if (has_library(folder)) {
            return folder;
        }
    }
    std::error_code error; // of the packages of libreoffice.org: /opt/libreoffice26.8/program
    for (const auto& each : std::filesystem::directory_iterator("/opt", error)) {
        if (each.path().filename().string().starts_with("libreoffice") &&
            has_library(each.path() / "program")) {
            return each.path() / "program";
        }
    }
    return {};
}

void set_office_tools(OfficeTools all) {
    tools() = std::move(all);
}

std::string file_address(const std::filesystem::path& file) {
    constexpr std::string_view digits = "0123456789ABCDEF";
    constexpr std::string_view plain = "/-_.~";
    std::string address = "file://";
    for (const char each : file.string()) {
        const auto byte = static_cast<unsigned char>(each);
        if ((each >= 'a' && each <= 'z') || (each >= 'A' && each <= 'Z') ||
            (each >= '0' && each <= '9') || plain.contains(each)) {
            address += each;
        } else {
            address += '%';
            address += digits[byte >> 4U];
            address += digits[byte & 15U];
        }
    }
    return address;
}

OfficeResult with_pdf_of(const std::filesystem::path& document, const std::string& password,
                         const std::stop_token& stop,
                         const std::function<void(const std::filesystem::path& pdf)>& use) {
    const OfficeTools& with = tools();
    const std::filesystem::path libreoffice =
        with.libreoffice.empty() ? find_libreoffice() : with.libreoffice;
    if (with.program.empty() || libreoffice.empty()) {
        return OfficeResult::NoLibreOffice;
    }
    // In the memory if possible, and nobody else can read it.
    const char* const runtime = std::getenv("XDG_RUNTIME_DIR"); // NOLINT(concurrency-mt-unsafe)
    std::error_code error;
    std::string folder =
        ((runtime != nullptr && *runtime == '/' ? std::filesystem::path(runtime)
                                                : std::filesystem::temp_directory_path(error)) /
         "ord-office-XXXXXX")
            .string();
    if (mkdtemp(folder.data()) == nullptr) {
        return OfficeResult::Damaged;
    }
    struct Remover {
        std::filesystem::path folder;
        ~Remover() {
            std::error_code ignored;
            std::filesystem::remove_all(folder, ignored);
        }
    } const remover{folder};
    const std::filesystem::path pdf = remover.folder / "document.pdf";
    // LibreOffice puts a lock file beside a document, so it gets a copy.
    const std::filesystem::path copy =
        remover.folder / ("document" + document.extension().string());
    if (!std::filesystem::copy_file(document, copy, error)) {
        return OfficeResult::Damaged;
    }

    std::array<int, 2> pipe{};
    if (pipe2(pipe.data(), O_CLOEXEC) != 0) {
        return OfficeResult::Damaged;
    }
    // Short enough for the buffer of the pipe, so that this does not wait
    static_cast<void>(
        !write(pipe[1], password.data(), std::min<std::size_t>(password.size(), 4096)));
    close(pipe[1]);
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, pipe[0], STDIN_FILENO);
    posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
    std::array<std::string, 5> words{with.program.string(), libreoffice.string(),
                                     file_address(copy), file_address(pdf), with.profile.string()};
    std::array<char*, 6> arguments{};
    std::ranges::transform(words, arguments.begin(), [](std::string& word) { return word.data(); });
    std::vector<char*> environment;
    std::string temporary = "TMPDIR=" + folder;
    for (char** each = environ; *each != nullptr; ++each) {
        // Libraries for Ord are not for LibreOffice.
        if (!std::string_view(*each).starts_with("LD_") &&
            !std::string_view(*each).starts_with("TMPDIR=")) {
            environment.push_back(*each);
        }
    }
    environment.push_back(temporary.data());
    environment.push_back(nullptr);
    pid_t child = 0;
    const int failed = posix_spawn(&child, words[0].c_str(), &actions, nullptr, arguments.data(),
                                   environment.data());
    posix_spawn_file_actions_destroy(&actions);
    close(pipe[0]);
    if (failed != 0) {
        return OfficeResult::NoLibreOffice;
    }
    const auto end = std::chrono::steady_clock::now() + longest;
    int status = 0;
    while (waitpid(child, &status, WNOHANG) == 0) {
        if (stop.stop_requested() || std::chrono::steady_clock::now() > end) {
            kill(child, SIGKILL);
            waitpid(child, &status, 0);
            return stop.stop_requested() ? OfficeResult::Stopped : OfficeResult::Damaged;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) > static_cast<int>(OfficeResult::NoLibreOffice)) {
        return OfficeResult::Damaged; // LibreOffice crashed
    }
    const auto result = static_cast<OfficeResult>(WEXITSTATUS(status));
    if (result == OfficeResult::Done) {
        use(pdf);
    }
    return result;
}

} // namespace ord
