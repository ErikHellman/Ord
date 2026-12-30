// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/large_text.h"
#include "core/piped_input.h"

#include <gtest/gtest.h>

#include <array>
#include <fcntl.h>
#include <fstream>
#include <functional>
#include <thread>
#include <unistd.h>

using namespace ord;
using namespace std::chrono_literals;

namespace {

bool wait_for(const std::function<bool()>& done) {
    for (int i = 0; i < 300; ++i) {
        if (done()) {
            return true;
        }
        std::this_thread::sleep_for(10ms);
    }
    return false;
}

struct Pipe {
    std::array<int, 2> ends{};
    Pipe() { EXPECT_EQ(::pipe2(ends.data(), O_CLOEXEC), 0); }
    ~Pipe() {
        ::close(ends[0]);
        if (ends[1] >= 0) {
            ::close(ends[1]);
        }
    }
    void put(std::string_view text) const {
        EXPECT_EQ(::write(ends[1], text.data(), text.size()), static_cast<ssize_t>(text.size()));
    }
    void end() { ::close(std::exchange(ends[1], -1)); }
};

} // namespace

TEST(PipedInput, ShortOutputIsAText) {
    Pipe pipe;
    pipe.put("one\ntwo\n");
    pipe.end();
    const PipedInput input = read_piped_input(pipe.ends[0]);
    EXPECT_EQ(input.text, "one\ntwo\n");
    EXPECT_TRUE(input.stream.empty());
}

TEST(PipedInput, OutputThatGoesOnGrowsInAFile) {
    Pipe pipe;
    pipe.put("one\n");
    const PipedInput input = read_piped_input(pipe.ends[0], 20ms);
    ASSERT_TRUE(is_stream_file(input.stream));
    const auto text = LargeText::open(input.stream);
    ASSERT_TRUE(text.has_value());
    EXPECT_EQ((*text)->read(0, 100), "one\n");
    EXPECT_TRUE((*text)->is_writable());
    pipe.put("two\n");
    EXPECT_TRUE(wait_for([&] { return (*text)->look(input.stream) == LargeText::Growth::Longer; }));
    EXPECT_EQ((*text)->read(0, 100), "one\ntwo\n");
    pipe.end();
    EXPECT_TRUE(wait_for([&] { return !(*text)->is_writable(); }));
    std::filesystem::remove(input.stream);
}

TEST(PipedInput, TheOtherProgramEndsWhenNobodyReads) {
    Pipe pipe;
    pipe.put("one\n");
    const PipedInput input = read_piped_input(pipe.ends[0], 20ms);
    std::filesystem::remove(input.stream);
    ::signal(SIGPIPE, SIG_IGN); // NOLINT(performance-no-int-to-ptr)
    EXPECT_TRUE(wait_for([&] { return ::write(pipe.ends[1], "x", 1) < 0; }));
}

TEST(PipedInput, KnowsItsFiles) {
    EXPECT_FALSE(is_stream_file("/etc/hostname"));
    EXPECT_FALSE(is_stream_file(stream_folder() / "../recovery/lock"));
    const auto made = make_stream_file();
    ASSERT_TRUE(made.has_value());
    EXPECT_TRUE(is_stream_file(made->first));
    // An old one goes away, but not while somebody uses it.
    std::filesystem::last_write_time(made->first,
                                     std::filesystem::file_time_type::clock::now() - 1h);
    const auto second = make_stream_file();
    EXPECT_TRUE(std::filesystem::exists(made->first));
    ::close(made->second);
    const auto third = make_stream_file();
    EXPECT_FALSE(std::filesystem::exists(made->first));
    for (const auto& file : {second, third}) {
        std::filesystem::remove(file->first);
        ::close(file->second);
    }
}
