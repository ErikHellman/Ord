// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/vaka.h"

#include <gtest/gtest.h>

#include <csignal>

namespace ord {
namespace {

const std::string session = "0123abcd-0000-4000-8000-00000000000a";

VakaSource source() {
    return {.release = "0.6.0",
            .environment = "debug",
            .install = "random",
            .session = "now",
            .system = "Fedora Linux",
            .system_version = "45",
            .tags = {{"qt", "6.12.1"}}};
}

const std::string crash_file = "ord-crash 1\nsignal 11\ntime 100\nstarted 40\nprocess 7\nsession " +
                               session +
                               "\nrelease 0.5.0\nimage 1000 500 abcd ord\n"
                               "image 8000 100 ef01 libc.so.6\nframe 1010\nframe 8020\nframe 9\n";

TEST(CrashReports, Read) {
    const auto report = read_crash_report(crash_file);
    ASSERT_TRUE(report);
    EXPECT_EQ(report->signal, SIGSEGV);
    EXPECT_FALSE(report->freeze);
    EXPECT_EQ(report->time, 100);
    EXPECT_EQ(report->started, 40);
    EXPECT_EQ(report->session, session);
    ASSERT_EQ(report->images.size(), 2U);
    EXPECT_EQ(report->images[1].name, "libc.so.6");
    EXPECT_EQ(report->frames, (std::vector<std::uint64_t>{0x1010, 0x8020, 9}));
}

TEST(CrashReports, UsesWhatIsThereOfADamagedOne) {
    EXPECT_FALSE(read_crash_report(""));
    EXPECT_FALSE(read_crash_report("ord-crash 2\n"));
    EXPECT_FALSE(read_crash_report("ord-crash 1\nsignal 11\n"));
    EXPECT_FALSE(read_crash_report("ord-crash 1\nsignal 99\n"));
    // It ended in the middle of the frames.
    const auto cut = read_crash_report(crash_file.substr(0, crash_file.size() - 10));
    ASSERT_TRUE(cut);
    EXPECT_EQ(cut->frames.size(), 1U);
    // Never a name with a folder or anything strange in it
    std::string strange = crash_file;
    strange.replace(strange.find("libc.so.6"), 9, "/home/ann");
    EXPECT_EQ(read_crash_report(strange)->images.size(), 1U);
}

TEST(Vaka, ItemsFollowTheContract) {
    const VakaTime time(std::chrono::milliseconds(1'500));
    EXPECT_EQ(event_item(source(), "git_blame", R"({"on":true})", time),
              R"({"type":"event","platform":"linux","release":"0.6.0","environment":"debug",)"
              R"("anon_id":"random","session_id":"now","timestamp":"1970-01-01T00:00:01.500Z",)"
              R"("name":"git_blame","props":{"on":true},"device":{"os_name":"Fedora Linux",)"
              R"("os_version":"45","app_version":"0.6.0"}})");
    EXPECT_EQ(session_item(source(), "ok", VakaTime(), time),
              R"({"type":"session","platform":"linux","release":"0.6.0","environment":"debug",)"
              R"("anon_id":"random","session_id":"now","status":"ok",)"
              R"("started":"1970-01-01T00:00:00.000Z","timestamp":"1970-01-01T00:00:01.500Z",)"
              R"("duration_ms":1500,"device":{"os_name":"Fedora Linux","os_version":"45",)"
              R"("app_version":"0.6.0"}})");
}

TEST(Vaka, CrashesHaveTheBuildIdsAndEndTheirSession) {
    const auto report = read_crash_report(crash_file);
    const std::string json = crash_item(source(), *report, "event");
    EXPECT_EQ(
        json,
        R"({"type":"error","platform":"linux","release":"0.5.0","environment":"debug",)"
        R"("anon_id":"random","session_id":")" +
            session +
            R"(","event_id":"event","timestamp":"1970-01-01T00:01:40.000Z","level":"fatal",)"
            R"("fatal":true,"handled":false,"exceptions":[{"type":"SIGSEGV",)"
            R"("value":"Segmentation fault","stacktrace":[)"
            R"({"instruction_addr":"0x0000000000001010","package":"ord","in_app":true},)"
            R"({"instruction_addr":"0x0000000000008020","package":"libc.so.6","in_app":false},)"
            R"({"instruction_addr":"0x0000000000000009","in_app":false}]}],"debug_images":[)"
            R"({"type":"elf","code_id":"abcd","code_file":"ord",)"
            R"("image_addr":"0x0000000000001000","image_size":1280},)"
            R"({"type":"elf","code_id":"ef01","code_file":"libc.so.6",)"
            R"("image_addr":"0x0000000000008000","image_size":256}],)"
            R"("tags":{"mechanism":"signal","qt":"6.12.1"},"device":{"os_name":"Fedora Linux",)"
            R"("os_version":"45","app_version":"0.5.0"}})");
    const std::string ended = ended_session_item(source(), *report);
    EXPECT_TRUE(ended.contains(R"("session_id":")" + session + R"(","status":"crashed")"));
    EXPECT_TRUE(ended.contains(R"("duration_ms":60000)"));
}

TEST(Vaka, FreezesAreHangs) {
    std::string file = crash_file;
    file.replace(file.find("signal 11"), 9, "freeze 2500");
    const auto report = read_crash_report(file);
    ASSERT_TRUE(report);
    const std::string json = crash_item(source(), *report, "event");
    EXPECT_TRUE(
        json.contains(R"("type":"AppHang","value":"Application not responding for 2500 ms")"));
    EXPECT_TRUE(json.contains(R"("mechanism":"hang")"));
    EXPECT_TRUE(json.contains(R"("fatal":false,"handled":false)"));
    EXPECT_TRUE(ended_session_item(source(), *report).contains(R"("status":"abnormal")"));
}

TEST(Vaka, QueueKeepsWhatWasNotSent) {
    VakaQueue queue;
    queue.add(VakaItem::Kind::Crash, "{1}");
    queue.add(VakaItem::Kind::Usage, "{2}");
    queue.add(VakaItem::Kind::Usage, "{3}");
    const auto two = queue.batch(2);
    EXPECT_EQ(vaka_batch(two), R"({"sdk":{"name":"ord","version":"1"},"items":[{1},{2}]})");
    EXPECT_EQ(queue.size(), 3U);
    queue.drop(VakaItem::Kind::Crash); // while the two are on their way
    queue.remove(two);
    ASSERT_EQ(queue.size(), 1U);
    VakaQueue again;
    again.decode(queue.encode());
    EXPECT_EQ(again.batch().front().json, "{3}");
    again.decode("damaged");
    again.decode(queue.encode().substr(0, 20));
    EXPECT_EQ(again.size(), 1U);
}

TEST(Vaka, QueueHasALimit) {
    VakaQueue queue;
    for (int i = 0; i < 30; ++i) {
        queue.add(VakaItem::Kind::Usage, std::string(100'000, static_cast<char>('a' + i)));
    }
    EXPECT_EQ(queue.size(), 10U);
    EXPECT_EQ(queue.batch(1).front().json.front(), 'a' + 20);
}

TEST(Vaka, FollowsTheAnswers) {
    EXPECT_EQ(vaka_answer(202), VakaAnswer::Taken);
    EXPECT_EQ(vaka_answer(400), VakaAnswer::Refused);
    EXPECT_EQ(vaka_answer(401), VakaAnswer::Stop);
    EXPECT_EQ(vaka_answer(413), VakaAnswer::Split);
    for (const int status : {0, 429, 500, 503}) {
        EXPECT_EQ(vaka_answer(status), VakaAnswer::Later);
    }
    EXPECT_EQ(vaka_pause(1), std::chrono::seconds(60));
    EXPECT_EQ(vaka_pause(2), std::chrono::seconds(120));
    EXPECT_EQ(vaka_pause(50), std::chrono::seconds(300));
}

} // namespace
} // namespace ord
