// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/remote_path.h"

#include <fstream>
#include <gtest/gtest.h>

namespace ord {
namespace {

TEST(RemotePath, ReadsWhatPeopleWrite) {
    EXPECT_EQ(parse_remote("box:/etc/hosts"), (RemotePlace{"box", "/etc/hosts"}));
    EXPECT_EQ(parse_remote("me@box.example:~/site/"), (RemotePlace{"me@box.example", "~/site"}));
    EXPECT_EQ(parse_remote("box:"), (RemotePlace{"box", "~"}));
    EXPECT_EQ(parse_remote("box:/a/../b//c"), (RemotePlace{"box", "/b/c"}));
    EXPECT_EQ(parse_remote("[::1]:/etc"), (RemotePlace{"[::1]", "/etc"}));
    EXPECT_EQ(parse_remote("notes.txt:12"), std::nullopt);
    EXPECT_EQ(parse_remote("box:notes"), std::nullopt);
    EXPECT_EQ(parse_remote("/a:/b"), std::nullopt);
    EXPECT_EQ(parse_remote("plain"), std::nullopt);
}

TEST(RemotePath, NeverStartsAnOption) {
    EXPECT_EQ(parse_remote("-oProxyCommand=touch:/x"), std::nullopt);
    EXPECT_FALSE(is_host_name("a b"));
    EXPECT_FALSE(is_host_name("a;b"));
    EXPECT_FALSE(is_host_name("$(b)"));
    EXPECT_FALSE(is_host_name(""));
    EXPECT_EQ(remote_place("ssh:/-F/x"), std::nullopt);
}

TEST(RemotePath, IsOnePathForAllOfOrd) {
    for (const char* text : {"box:/etc/hosts", "box:/", "box:~", "me@box:~/a b"}) {
        const RemotePlace place = parse_remote(text).value();
        EXPECT_TRUE(is_remote(place.file()));
        EXPECT_EQ(remote_place(place.file()), place) << text;
        EXPECT_EQ(remote_place(place.file().lexically_normal()), place) << text;
        EXPECT_EQ(place.shown(), text);
    }
    const RemotePlace root{.host = "box", .path = "/"};
    EXPECT_EQ(remote_place(root.file() / "etc"), (RemotePlace{"box", "/etc"}));
    EXPECT_FALSE(is_remote("/etc/hosts"));
    EXPECT_EQ(remote_place("/etc/hosts"), std::nullopt);
}

TEST(RemotePath, FindsTheHostsOfTheConfiguration) {
    const std::filesystem::path home = std::filesystem::path(testing::TempDir()) / "ord-hosts";
    std::filesystem::create_directories(home / ".ssh/more");
    std::ofstream(home / ".ssh/config")
        << "# Host no\nInclude more/*.conf\nHost web *.example !bad\n"
           "  HostName 10.0.0.1\nhost=db \"cache\" web\n"
           "Host *\n  User me\nMatch host x\nInclude ~/other\n";
    std::ofstream(home / ".ssh/more/a.conf") << "Host first\nInclude config\n";
    std::ofstream(home / "other") << "Host last";
    EXPECT_EQ(ssh_hosts(home / ".ssh/config"),
              (std::vector<std::string>{"first", "web", "db", "cache", "last"}));
    EXPECT_TRUE(ssh_hosts(home / "none").empty());
    std::filesystem::remove_all(home);
}

} // namespace
} // namespace ord
