// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/crash_guard.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <climits>
#include <csignal>
#include <cstring>
#include <ctime>
#include <dlfcn.h>
#include <elf.h>
#include <fcntl.h>
#include <link.h>
#include <optional>
#include <span>
#include <sys/syscall.h>
#include <ucontext.h>
#include <unistd.h>
#include <unwind.h>

// Most of this runs in a program that is broken, so it uses no heap and no locks: only functions
// that signal-safety(7) names, _dl_find_object(), which is made for this, and the unwinder.
namespace ord {
namespace {

constexpr std::array crash_signals{SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGTRAP, SIGSYS};
constexpr std::size_t most_frames = 100;

struct State {
    std::array<char, PATH_MAX> file{};
    std::array<char, 40> session{};
    std::array<char, 32> release{};
    std::int64_t started = 0;
    std::array<struct sigaction, crash_signals.size()> before{};
    stack_t stack_before{};
    bool installed = false;
};
State state;                                             // NOLINT(*-global-*)
alignas(16) std::array<char, 128UZ * 1024> signal_stack; // NOLINT(*-global-*)
std::atomic<pid_t> crashed_thread = 0;                   // NOLINT(*-global-*)

pid_t this_thread() {
    return static_cast<pid_t>(::syscall(SYS_gettid)); // NOLINT(*-vararg)
}

void copy_text(std::span<char> to, std::string_view text) {
    const std::size_t size = std::min(text.size(), to.size() - 1);
    std::memcpy(to.data(), text.data(), size);
    to[size] = '\0';
}

// Collects a file in a small buffer.
class Writer {
public:
    explicit Writer(int file) : file_(file) {}
    explicit Writer(std::string* text) : text_(text) {}

    Writer& operator<<(std::string_view text) {
        for (const char c : text) {
            if (used_ == buffer_.size()) {
                flush();
            }
            buffer_[used_++] = c;
        }
        return *this;
    }
    Writer& number(std::uint64_t value, unsigned base) {
        std::array<char, 20> digits{};
        std::size_t at = digits.size();
        do {
            digits[--at] = "0123456789abcdef"[value % base];
            value /= base;
        } while (value != 0);
        return *this << std::string_view(digits).substr(at);
    }
    void flush() {
        if (text_ != nullptr) {
            text_->append(buffer_.data(), used_);
        } else {
            for (std::size_t at = 0; at < used_;) {
                const ssize_t written = ::write(file_, buffer_.data() + at, used_ - at);
                if (written < 0 && errno != EINTR) {
                    break;
                }
                at += written > 0 ? static_cast<std::size_t>(written) : 0;
            }
        }
        used_ = 0;
    }

private:
    int file_ = -1;
    std::string* text_ = nullptr;
    std::array<char, 1024> buffer_{};
    std::size_t used_ = 0;
};

template <typename T>
const T* at_address(std::uintptr_t address) {
    // NOLINTNEXTLINE(performance-no-int-to-ptr,*-reinterpret-cast)
    return reinterpret_cast<const T*>(address);
}

// The build ID in the memory of a loaded file
std::span<const unsigned char> build_id(const dl_find_object& object) {
    const auto start =
        reinterpret_cast<std::uintptr_t>(object.dlfo_map_start); // NOLINT(*-reinterpret-cast)
    const auto end =
        reinterpret_cast<std::uintptr_t>(object.dlfo_map_end); // NOLINT(*-reinterpret-cast)
    const auto* const header = at_address<ElfW(Ehdr)>(start);
    if (end - start < sizeof *header ||
        std::memcmp(std::data(header->e_ident), ELFMAG, SELFMAG) != 0 ||
        header->e_phoff + (std::size_t{header->e_phnum} * sizeof(ElfW(Phdr))) > end - start) {
        return {};
    }
    const std::span programs(at_address<ElfW(Phdr)>(start + header->e_phoff), header->e_phnum);
    for (const ElfW(Phdr) & program : programs) {
        std::uintptr_t at = object.dlfo_link_map->l_addr + program.p_vaddr;
        if (program.p_type != PT_NOTE || at < start || at > end || program.p_memsz > end - at) {
            continue;
        }
        const std::uintptr_t notes_end = at + program.p_memsz;
        while (notes_end - at > sizeof(ElfW(Nhdr))) {
            const auto* const note = at_address<ElfW(Nhdr)>(at);
            const auto padded = [](std::size_t size) { return (size + 3) & ~std::size_t{3}; };
            const std::uintptr_t name = at + sizeof *note;
            const std::size_t size = sizeof *note + padded(note->n_namesz) + padded(note->n_descsz);
            if (size > notes_end - at) {
                break;
            }
            if (note->n_type == NT_GNU_BUILD_ID && note->n_namesz == 4 &&
                std::memcmp(at_address<char>(name), "GNU", 4) == 0) {
                return {at_address<unsigned char>(name + 4), note->n_descsz};
            }
            at += size;
        }
    }
    return {};
}

std::optional<dl_find_object> object_at(std::uintptr_t address) {
    dl_find_object object{};
    // NOLINTNEXTLINE(performance-no-int-to-ptr,*-reinterpret-cast,*-const-cast)
    return _dl_find_object(reinterpret_cast<void*>(address), &object) == 0 ? std::optional(object)
                                                                           : std::nullopt;
}

// Writes the frames, and each library before its first one.
class Frames {
public:
    explicit Frames(Writer& out) : out_(&out) {}

    void add(std::uintptr_t address) {
        if (count_++ >= most_frames) {
            return;
        }
        const auto object = object_at(address);
        if (!object) {
            // Not an address of code. A broken pointer can even be letters of a text.
            *out_ << "frame 0\n";
            return;
        }
        const auto base =
            reinterpret_cast<std::uintptr_t>(object->dlfo_map_start); // NOLINT(*-reinterpret-cast)
        if (std::ranges::find(images_, base) == images_.end() && image_count_ < images_.size()) {
            images_[image_count_++] = base;
            const auto end = reinterpret_cast<std::uintptr_t>(
                object->dlfo_map_end); // NOLINT(*-reinterpret-cast)
            *out_ << "image ";
            out_->number(base, 16) << " ";
            out_->number(end - base, 16) << " ";
            const auto id = build_id(*object);
            for (const unsigned char byte : id.first(std::min<std::size_t>(id.size(), 64))) {
                out_->number(byte >> 4U, 16).number(byte & 15U, 16);
            }
            const char* const path = object->dlfo_link_map->l_name;
            std::string_view name = path != nullptr ? path : "";
            name.remove_prefix(name.rfind('/') == std::string_view::npos ? 0 : name.rfind('/') + 1);
            // The program itself has no name there.
            *out_ << (id.empty() ? "0 " : " ") << (name.empty() ? "ord" : name) << "\n";
        }
        *out_ << "frame ";
        out_->number(address, 16) << "\n";
    }

private:
    Writer* out_;
    std::size_t count_ = 0;
    std::array<std::uintptr_t, 64> images_{};
    std::size_t image_count_ = 0;
};

struct Registers {
    std::uintptr_t place = 0; // of the instruction
    std::uintptr_t stack = 0;
};

Registers registers_of(const void* context) {
    const auto& machine = static_cast<const ucontext_t*>(context)->uc_mcontext;
#if defined(__x86_64__)
    return {.place = static_cast<std::uintptr_t>(machine.gregs[REG_RIP]),
            .stack = static_cast<std::uintptr_t>(machine.gregs[REG_RSP])};
#elif defined(__aarch64__)
    return {.place = machine.pc, .stack = 0};
#else
    return {};
#endif
}

// Calls `then` with the frames below the signal handler that calls this, without the first one.
template <typename Then>
void walk(std::uintptr_t from, Then then) {
    struct Walk {
        std::uintptr_t from;
        Then* then;
        bool found = false;
        std::size_t count = 0;
    };
    Walk walk{.from = from, .then = &then};
    _Unwind_Backtrace(
        [](_Unwind_Context* context, void* data) {
            auto& now = *static_cast<Walk*>(data);
            const std::uintptr_t address = _Unwind_GetIP(context);
            if (now.found) {
                (*now.then)(address);
            }
            now.found = now.found || address == now.from;
            return ++now.count < most_frames ? _URC_NO_REASON : _URC_END_OF_STACK;
        },
        &walk);
}

void write_head(Writer& out) {
    timespec now{};
    ::clock_gettime(CLOCK_REALTIME, &now);
    out << "time ";
    out.number(static_cast<std::uint64_t>(now.tv_sec), 10) << "\nstarted ";
    out.number(static_cast<std::uint64_t>(state.started), 10) << "\nprocess ";
    out.number(static_cast<std::uint64_t>(::getpid()), 10)
        << "\nsession " << state.session.data() << "\nrelease " << state.release.data() << "\n";
}

void set_default(int signal) {
    struct sigaction action{};
    action.sa_handler = SIG_DFL;
    ::sigaction(signal, &action, nullptr);
}

void write_crash(int signal, const void* context) {
    // NOLINTNEXTLINE(*-vararg)
    const int file = ::open(state.file.data(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (file < 0) {
        return;
    }
    Writer out(file);
    out << "ord-crash 1\nsignal ";
    out.number(static_cast<std::uint64_t>(signal), 10) << "\n";
    write_head(out);
    Frames frames(out);
    const Registers registers = registers_of(context);
    frames.add(registers.place);
    out.flush(); // Reading a broken stack can be the next crash.
    if (!object_at(registers.place) && registers.stack != 0 &&
        registers.stack % sizeof(std::uintptr_t) == 0) {
        // A call of a broken pointer. The stack has the place of the call.
        const std::uintptr_t caller = *at_address<std::uintptr_t>(registers.stack);
        if (object_at(caller)) {
            frames.add(caller);
        }
    }
    walk(registers.place, [&](std::uintptr_t address) {
        if (address != 0) {
            frames.add(address);
            out.flush();
        }
    });
    out.flush();
    ::close(file);
}

void crash_handler(int signal, siginfo_t* info, void* context) {
    const int error = errno;
    const pid_t me = this_thread();
    pid_t nobody = 0;
    if (crashed_thread.compare_exchange_strong(nobody, me)) {
        // If this hangs, the program ends all the same.
        set_default(SIGALRM);
        ::alarm(3);
        write_crash(signal, context);
        ::alarm(0);
    } else if (nobody != me) {
        // Another thread writes, and then ends the program.
        ::sleep(4); // NOLINT(concurrency-mt-unsafe): it is safe in a handler of signals
    }
    for (const int each : crash_signals) {
        set_default(each);
    }
    errno = error;
    if (info->si_code <= 0) { // from a call such as abort(), and not from the next instruction
        ::syscall(SYS_tgkill, ::getpid(), me, signal); // NOLINT(*-vararg)
    }
}

// For a thread that does not answer
int freeze_signal() {
    return SIGRTMIN + 6;
}
struct Stopped {
    std::array<std::uintptr_t, most_frames> frames{};
    std::size_t count = 0;
    std::atomic<int> state = 0; // 1: wanted, 2: there
};
Stopped stopped; // NOLINT(*-global-*)

void freeze_handler(int /*signal*/, siginfo_t* /*info*/, void* context) {
    const int error = errno;
    if (stopped.state.load() == 1) {
        const Registers registers = registers_of(context);
        stopped.frames[0] = registers.place;
        stopped.count = 1;
        walk(registers.place, [](std::uintptr_t address) {
            if (address != 0 && stopped.count < stopped.frames.size()) {
                stopped.frames[stopped.count++] = address;
            }
        });
        stopped.state = 2;
    }
    errno = error;
}

} // namespace

bool CrashGuard::installed() {
    return state.installed;
}

void CrashGuard::install(const std::filesystem::path& folder, std::string_view session,
                         std::string_view release) {
    if (state.installed) {
        return;
    }
    const std::string file = (folder / "crash-").native() + std::string(session);
    if (file.size() >= state.file.size()) {
        return;
    }
    copy_text(state.file, file);
    copy_text(state.session, session);
    copy_text(state.release, release);
    state.started = static_cast<std::int64_t>(::time(nullptr));
    crashed_thread = 0;

    // For a stack that is full
    stack_t stack{};
    stack.ss_sp = signal_stack.data();
    stack.ss_size = signal_stack.size();
    ::sigaltstack(&stack, &state.stack_before);

    struct sigaction action{};
    action.sa_sigaction = crash_handler;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    for (std::size_t i = 0; i < crash_signals.size(); ++i) {
        ::sigaction(crash_signals.at(i), &action, &state.before.at(i));
    }
    action.sa_sigaction = freeze_handler;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESTART;
    ::sigaction(freeze_signal(), &action, nullptr);
    state.installed = true;
}

void CrashGuard::remove() {
    if (!state.installed) {
        return;
    }
    for (std::size_t i = 0; i < crash_signals.size(); ++i) {
        ::sigaction(crash_signals.at(i), &state.before.at(i), nullptr);
    }
    // One that is on its way must not end the program.
    struct sigaction action{};
    action.sa_handler = SIG_IGN;
    ::sigaction(freeze_signal(), &action, nullptr);
    ::sigaltstack(&state.stack_before, nullptr);
    state.installed = false;
}

std::string CrashGuard::report_of(pid_t thread, int milliseconds) {
    if (!state.installed) {
        return {};
    }
    stopped.state = 1;
    // NOLINTNEXTLINE(*-vararg)
    if (::syscall(SYS_tgkill, ::getpid(), thread, freeze_signal()) != 0) {
        return {};
    }
    for (int i = 0; i < 100 && stopped.state != 2; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    int there = 2;
    if (!stopped.state.compare_exchange_strong(there, 0)) {
        stopped.state = 0; // It waits in the kernel and takes no signals.
        return {};
    }
    std::string text;
    Writer out(&text);
    out << "ord-crash 1\nfreeze ";
    out.number(static_cast<std::uint64_t>(std::max(milliseconds, 0)), 10) << "\n";
    write_head(out);
    Frames frames(out);
    for (const std::uintptr_t address : std::span(stopped.frames).first(stopped.count)) {
        frames.add(address);
    }
    out.flush();
    return text;
}

FreezeWatch::FreezeWatch(std::chrono::milliseconds limit, Then then)
    : thread_(this_thread()), step_(limit / steps), then_(std::move(then)),
      watcher_([this] { watch(); }) {}

FreezeWatch::~FreezeWatch() {
    ends_ = true;
    turn_.fetch_add(1);
    turn_.notify_one();
    wake_.notify_one();
    watcher_.join();
}

bool FreezeWatch::sleep() {
    std::unique_lock lock(mutex_);
    // Only the time that this thread sees counts, and not that of a sleeping computer.
    wake_.wait_for(lock, step_, [this] { return ends_.load(); });
    return !ends_;
}

void FreezeWatch::watch() {
    int reports = 0;
    while (!ends_) {
        const std::uint32_t turn = turn_.load(std::memory_order_acquire);
        if ((turn & 1U) == 0) {
            turn_.wait(turn);
        }
        const std::uint32_t begin = turn_.load(std::memory_order_acquire);
        int passed = 0;
        while (passed < steps && sleep() && turn_.load(std::memory_order_acquire) == begin &&
               (begin & 1U) != 0) {
            ++passed;
        }
        if (passed < steps || ends_ || reports == most_reports) {
            continue;
        }
        const std::string report =
            CrashGuard::report_of(thread_, static_cast<int>((step_ * passed).count()));
        if (report.empty()) {
            while (sleep() && turn_.load() == begin) {
            }
            continue;
        }
        ++reports;
        then_.began(report);
        while (sleep() && turn_.load(std::memory_order_acquire) == begin) {
            ++passed;
        }
        std::string whole = report;
        const std::size_t number = whole.find("freeze ") + 7;
        whole.replace(number, whole.find('\n', number) - number,
                      std::to_string((step_ * passed).count()));
        then_.ended(whole);
    }
}

} // namespace ord
