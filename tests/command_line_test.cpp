// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/command_line.h"

#include <gtest/gtest.h>

#include <fstream>

namespace ord {
namespace {

CommandLine parse(std::vector<const char*> arguments,
                  const std::filesystem::path& folder = "/work") {
    return parse_command_line(arguments, folder);
}

TEST(CommandLine, ReadsLinesAndColumns) {
    using Targets = std::vector<Target>;
    EXPECT_EQ(parse({"a.txt", "sub/../b.c:42", "/x/c.c:42:5"}).request.targets,
              (Targets{{.file = "/work/a.txt"},
                       {.file = "/work/b.c", .line = 42},
                       {.file = "/x/c.c", .line = 42, .column = 5}}));
    EXPECT_EQ(parse({":12", "a:b", "a:0", "a:1:x"}).request.targets,
              (Targets{{.file = "/work/:12"},
                       {.file = "/work/a:b"},
                       {.file = "/work/a:0"},
                       {.file = "/work/a:1:x"}}));
}

TEST(CommandLine, ReadsPlacesOnHosts) {
    using Targets = std::vector<Target>;
    EXPECT_EQ(parse({"box:/etc/hosts", "me@box:~/site/", "box:/var/log/syslog:120", "box:"})
                  .request.targets,
              (Targets{{.file = "ssh:/box/etc/hosts"},
                       {.file = "ssh:/me@box/~/site"},
                       {.file = "ssh:/box/var/log/syslog", .line = 120},
                       {.file = "ssh:/box/~"}}));
}

TEST(CommandLine, PrefersAFileWithThisName) {
    const std::filesystem::path folder = testing::TempDir();
    std::ofstream(folder / "log:12") << "x";
    EXPECT_EQ(parse({"log:12"}, folder).request.targets.front().file, folder / "log:12");
    EXPECT_EQ(parse({"log:12:3"}, folder).request.targets.front().line, 12U); // no such file
    std::filesystem::remove(folder / "log:12");
}

TEST(CommandLine, ReadsOptions) {
    const CommandLine line = parse({"-n", "-w", "--dark", "-", "--", "-n", "--"});
    EXPECT_TRUE(line.request.new_window && line.request.wait && line.read_input);
    EXPECT_EQ(line.dark, true);
    EXPECT_EQ(line.request.targets,
              (std::vector<Target>{{.file = "/work/-n"}, {.file = "/work/--"}}));
    EXPECT_TRUE(line.error.empty());
    EXPECT_EQ(parse({"--frob"}).error, "Unknown option: --frob");
    EXPECT_FALSE(parse({""}).error.empty());
    EXPECT_TRUE(parse({"-h"}).help);
    EXPECT_TRUE(parse({"-v"}).version);
}

TEST(OpenRequest, SurvivesTheSocket) {
    const OpenRequest request{
        .targets = {{.file = "/a\nb:7", .line = 3, .column = 9}, {.file = "/c"}},
        .text = std::string("x\0y", 3),
        .activation_token = "token",
        .new_window = true,
        .wait = true};
    const std::string bytes = request.encode();
    EXPECT_EQ(OpenRequest::decode(bytes), request);
    EXPECT_EQ(OpenRequest::decode(OpenRequest{}.encode()), OpenRequest{});
    // Any damage gives nothing, or another valid request, but never a crash.
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        EXPECT_FALSE(OpenRequest::decode(bytes.substr(0, i)));
        for (const char c : {'\0', '9', ':', '\xff'}) {
            std::string damaged = bytes;
            damaged[i] = c;
            std::ignore = OpenRequest::decode(damaged);
        }
    }
    EXPECT_FALSE(OpenRequest::decode(bytes + "1:0"));
    EXPECT_FALSE(OpenRequest::decode("ORD11:01:00:1:00:1:13:abc1:01:0")); // not absolute
}

} // namespace
} // namespace ord
