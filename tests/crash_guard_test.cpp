// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/crash_guard.h"
#include "core/crash_report.h"

#include <gtest/gtest.h>

#include <atomic>
#include <csignal>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <sys/wait.h>
#include <unistd.h>

namespace ord {
namespace {

const std::string session = "0123abcd-0000-4000-8000-00000000000a";

std::string content_of(const std::filesystem::path& file) {
    std::stringstream content;
    content << std::ifstream(file).rdbuf();
    return content.str();
}

class CrashGuardTest : public testing::Test {
protected:
    void SetUp() override {
        std::filesystem::remove_all(folder);
        std::filesystem::create_directories(folder);
    }

    // Does this in another process, which it ends. Gives the signal that ended it.
    template <typename Crash>
    int crash(Crash action) {
        const pid_t child = ::fork();
        if (child == 0) {
            CrashGuard::install(folder, session, "0.6.0");
            action();
            ::_exit(0);
        }
        int status = 0;
        ::waitpid(child, &status, 0);
        text = content_of(folder / ("crash-" + session));
        report = read_crash_report(text);
        return WIFSIGNALED(status) ? WTERMSIG(status) : 0;
    }

    std::filesystem::path folder = std::filesystem::path(testing::TempDir()) /
                                   (std::string("crash_guard_") +
                                    testing::UnitTest::GetInstance()->current_test_info()->name());
    std::string text;
    std::optional<CrashReport> report;
};

[[gnu::noinline]] void write_to(volatile int* place) {
    *place = 1;
}

TEST_F(CrashGuardTest, ABrokenPointer) {
    // The value of the pointer is text. It must not be in the report.
    const auto action = [] {
        write_to(reinterpret_cast<int*>(0x746572636573)); // NOLINT(*-reinterpret-cast,*-int-to-ptr)
    };
    EXPECT_EQ(crash(action), SIGSEGV);
    ASSERT_TRUE(report) << text;
    EXPECT_EQ(report->signal, SIGSEGV);
    EXPECT_EQ(report->session, session);
    EXPECT_EQ(report->release, "0.6.0");
    EXPECT_GT(report->started, 1'700'000'000);
    EXPECT_GE(report->time, report->started);
    EXPECT_GT(report->frames.size(), 3U) << text;
    ASSERT_FALSE(report->images.empty());
    EXPECT_EQ(report->images.front().name, "ord");
    EXPECT_GE(report->images.front().code_id.size(), 16U) << text;
    const auto& image = report->images.front();
    EXPECT_GE(report->frames.front(), image.base);
    EXPECT_LT(report->frames.front(), image.base + image.size);
    EXPECT_FALSE(text.contains("746572636573"));
    EXPECT_FALSE(text.contains("/"));
}

// The sanitizer would read the type of the function first, and that is another crash.
#ifdef __clang__
[[clang::no_sanitize("undefined")]]
#endif
void call_nothing() {
    void (*volatile nothing)() = nullptr;
    nothing();
}

TEST_F(CrashGuardTest, ACallOfNothing) {
    EXPECT_EQ(crash([] { call_nothing(); }), SIGSEGV);
    ASSERT_TRUE(report) << text;
    ASSERT_GT(report->frames.size(), 1U) << text;
    EXPECT_EQ(report->frames[0], 0U);
    EXPECT_NE(report->frames[1], 0U);
}

void fail() {
    throw std::runtime_error("secret");
}

TEST_F(CrashGuardTest, AnExceptionThatNobodyCatches) {
    EXPECT_EQ(crash([]() noexcept { fail(); }), SIGABRT);
    ASSERT_TRUE(report) << text;
    EXPECT_EQ(report->signal, SIGABRT);
    EXPECT_FALSE(text.contains("secret"));
}

#ifndef __SANITIZE_ADDRESS__
#if !defined(__has_feature) ||                                                                     \
    (!__has_feature(address_sanitizer) && !__has_feature(thread_sanitizer))
[[gnu::noinline]] int deeper(int depth) { // NOLINT(misc-no-recursion)
    std::array<volatile char, 1024> room{};
    room[static_cast<std::size_t>(depth) % room.size()] = 1;
    return depth < 0 ? 0 : deeper(depth + 1) + room[0];
}

TEST_F(CrashGuardTest, AFullStack) {
    EXPECT_EQ(crash([] { std::exit(deeper(1)); }), SIGSEGV);
    ASSERT_TRUE(report) << text;
    EXPECT_GT(report->frames.size(), 50U);
}
#endif
#endif

TEST_F(CrashGuardTest, AnotherThreadAndTwoAtATime) {
    const auto action = [] {
        std::atomic<int> ready = 0;
        const auto fall = [&ready] {
            ++ready;
            while (ready < 2) {
            }
            write_to(nullptr);
        };
        std::thread one(fall);
        std::thread two(fall);
        one.join();
        two.join();
    };
    EXPECT_EQ(crash(action), SIGSEGV);
    ASSERT_TRUE(report) << text;
    EXPECT_GT(report->frames.size(), 2U);
}

TEST_F(CrashGuardTest, NoFileWithoutACrashOrAfterRemove) {
    EXPECT_EQ(crash([] {}), 0);
    EXPECT_TRUE(std::filesystem::is_empty(folder));
    EXPECT_EQ(crash([] {
                  CrashGuard::remove();
                  std::abort();
              }),
              SIGABRT);
    EXPECT_TRUE(std::filesystem::is_empty(folder));
}

TEST_F(CrashGuardTest, AFreeze) {
    CrashGuard::install(folder, session, "0.6.0");
    std::atomic<int> began = 0;
    std::string last;
    {
        FreezeWatch watch(std::chrono::milliseconds(80),
                          {.began = [&](const std::string&) { ++began; },
                           .ended = [&](const std::string& whole) { last = whole; }});
        // Short work, again and again, and long rest
        for (int i = 0; i < 30; ++i) {
            watch.busy();
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
            watch.idle();
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        EXPECT_EQ(began, 0);
        watch.busy();
        std::this_thread::sleep_for(std::chrono::milliseconds(400));
        EXPECT_EQ(began, 1);
        watch.idle();
        std::this_thread::sleep_for(std::chrono::milliseconds(60));
    }
    CrashGuard::remove();
    const auto freeze = read_crash_report(last);
    ASSERT_TRUE(freeze) << last;
    EXPECT_TRUE(freeze->freeze);
    EXPECT_GE(freeze->milliseconds, 200);
    EXPECT_GT(freeze->frames.size(), 2U);
}

} // namespace
} // namespace ord
