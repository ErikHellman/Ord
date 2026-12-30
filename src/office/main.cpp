// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
//
// Makes a PDF of an office document with the library of LibreOffice, and ends. It is a program of
// its own, so that a document that breaks LibreOffice does not break Ord.
//
//   ord-office <program folder of LibreOffice> <document> <pdf> <profile folder>
//
// The document and the PDF are file: addresses. The password comes from the standard input.
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <dlfcn.h>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <string>
#include <string_view>
#include <sys/file.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <utility>

#include "core/office.h"

#ifndef __has_feature // GCC 13 and older
#define __has_feature(name) 0
#endif

namespace {

// The start of the C interface LibreOfficeKit, which only grows at its end
struct Kit;
struct Document;
using Callback = void (*)(int type, const char* text, void* data);
struct KitClass {
    std::size_t size;
    void (*destroy)(Kit*);
    Document* (*load)(Kit*, const char* address);
    char* (*error)(Kit*);
    Document* (*load_with_options)(Kit*, const char* address, const char* options);
    void (*free_error)(char*);
    void (*set_callback)(Kit*, Callback, void* data);
    char* (*filter_types)(Kit*);
    void (*set_features)(Kit*, unsigned long long features);
    void (*set_password)(Kit*, const char* address, const char* password);
};
struct Kit {
    KitClass* functions;
};
struct DocumentClass {
    std::size_t size;
    void (*destroy)(Document*);
    int (*save_as)(Document*, const char* address, const char* format, const char* options);
    int (*type)(Document*);
};
struct Document {
    DocumentClass* functions;
};
constexpr unsigned long long ask_for_passwords = 3; // to read, and to change
constexpr int password_to_read = 20;
constexpr int password_to_change = 21;
constexpr int spreadsheet = 1;

struct Question {
    Kit* kit;
    const char* address;
    std::string password;
    bool asked = false;
};

// A document cannot send anything, or get pictures from a server and so tell that it was opened.
bool forbid_network() {
#if defined(__x86_64__)
    constexpr std::uint32_t machine = AUDIT_ARCH_X86_64;
#elif defined(__aarch64__)
    constexpr std::uint32_t machine = AUDIT_ARCH_AARCH64;
#endif
    constexpr std::uint32_t no = SECCOMP_RET_ERRNO | 13U; // EACCES
    sock_filter rules[] = {
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, arch)),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, machine, 1, 0),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS),
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr)),
        BPF_JUMP(BPF_JMP | BPF_JGE | BPF_K, 0x40000000, 5, 0), // the calls of x32
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_io_uring_setup, 4, 0),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_socket, 0, 2),
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, args)),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AF_UNIX, 0, 1),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
        BPF_STMT(BPF_RET | BPF_K, no),
    };
    const sock_fprog program{.len = std::size(rules), .filter = rules};
    return prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) == 0 &&
           prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &program) == 0;
}

// Settings that LibreOffice reads when it starts. They come again each time, in case that it
// changed them.
bool write_settings(const std::filesystem::path& profile) {
    std::error_code error;
    std::filesystem::create_directories(profile / "user", error);
    std::ofstream out(profile / "user/registrymodifications.xcu");
    out << R"(<?xml version="1.0" encoding="UTF-8"?>
<oor:items xmlns:oor="http://openoffice.org/2001/registry" xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance">
)";
    for (const auto& [name, value] : {std::pair{"DisableMacrosExecution", "true"},
                                      {"DisableActiveContent", "true"},
                                      {"BlockUntrustedRefererLinks", "true"},
                                      {"MacroSecurityLevel", "3"}}) {
        out << R"(<item oor:path="/org.openoffice.Office.Common/Security/Scripting"><prop oor:name=")"
            << name << R"(" oor:op="fuse"><value>)" << value << "</value></prop></item>\n";
    }
    out << "</oor:items>\n";
    return out.flush().good();
}

// PDF has no pages above 200 inches. LibreOffice then makes the page smaller, and says so.
bool has_scaled_page(const char* address) {
    std::ifstream in(std::string(address).substr(std::string_view("file://").size()),
                     std::ios::binary);
    const std::string all{std::istreambuf_iterator<char>(in), {}};
    return all.contains("/UserUnit");
}

} // namespace

int main(int count, char** arguments) {
    using ord::OfficeResult;
    const auto leave = [](OfficeResult result) {
        _exit(static_cast<int>(result)); // the end of LibreOffice takes long, and can fail
    };
    if (count == 2 && std::string_view(arguments[1]) == "--test-network") {
        const bool open_before = socket(AF_INET, SOCK_STREAM, 0) >= 0;
        const bool closed = forbid_network() && socket(AF_INET, SOCK_STREAM, 0) < 0 &&
                            socket(AF_INET6, SOCK_DGRAM, 0) < 0 &&
                            socket(AF_UNIX, SOCK_STREAM, 0) >= 0;
        _exit(open_before && closed ? 0 : 1);
    }
    if (count != 5) {
        leave(OfficeResult::Damaged);
    }
    prctl(PR_SET_PDEATHSIG, SIGKILL);
#if !__has_feature(address_sanitizer) && !__has_feature(thread_sanitizer) // They reserve terabytes.
    const rlimit memory{.rlim_cur = 4ULL << 30U, .rlim_max = 4ULL << 30U};
    setrlimit(RLIMIT_DATA, &memory);
#endif
    // It looks for a graphics card, and needs much memory.
    setenv("SAL_DISABLE_OPENCL", "1", 1); // NOLINT(concurrency-mt-unsafe): the only thread
    const std::string folder = arguments[1];
    const std::filesystem::path profile = arguments[4];
    if (!forbid_network()) {
        leave(OfficeResult::Damaged);
    }

    void* library = nullptr;
    for (const char* name : {"/libsofficeapp.so", "/libmergedlo.so"}) {
        library = library != nullptr ? library : dlopen((folder + name).c_str(), RTLD_LAZY);
    }
    using Start = Kit* (*)(const char* folder, const char* profile);
    const auto start = library != nullptr
                           ? reinterpret_cast<Start>(dlsym(library, "libreofficekit_hook_2"))
                           : nullptr;
    if (start == nullptr) {
        leave(OfficeResult::NoLibreOffice);
    }
    // One at a time uses the profile.
    std::error_code error;
    std::filesystem::create_directories(profile, error);
    const int lock = open((profile / "ord-lock").c_str(), // NOLINT(*-vararg)
                          O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    flock(lock, LOCK_EX);
    if (!write_settings(profile)) {
        leave(OfficeResult::Damaged);
    }
    Kit* const kit = start(folder.c_str(), ord::file_address(profile).c_str());
    if (kit == nullptr) {
        leave(OfficeResult::NoLibreOffice);
    }

    Question question{.kit = kit,
                      .address = arguments[2],
                      .password = {std::istreambuf_iterator<char>(std::cin), {}}};
    kit->functions->set_features(kit, ask_for_passwords);
    kit->functions->set_callback(
        kit,
        [](int type, const char* /*text*/, void* data) {
            auto& ask = *static_cast<Question*>(data);
            if (type != password_to_read && type != password_to_change) {
                return;
            }
            const bool give = type == password_to_read && !ask.asked && !ask.password.empty();
            ask.asked = ask.asked || type == password_to_read;
            ask.kit->functions->set_password(ask.kit, ask.address,
                                             give ? ask.password.c_str() : nullptr);
        },
        &question);
    // Without a word in the options, macros never run.
    Document* const document = kit->functions->load_with_options(kit, arguments[2], "");
    if (document == nullptr) {
        leave(question.asked ? OfficeResult::NeedsPassword : OfficeResult::Damaged);
    }
    const auto save = [&](const char* options) {
        return document->functions->save_as(document, arguments[3], "pdf", options) != 0;
    };
    // A sheet is one page, if it is not too long for that.
    if (document->functions->type(document) == spreadsheet &&
        save(R"({"SinglePageSheets":{"type":"boolean","value":"true"}})") &&
        !has_scaled_page(arguments[3])) {
        leave(OfficeResult::Done);
    }
    leave(save(nullptr) ? OfficeResult::Done : OfficeResult::Damaged);
}
