// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/usage.h"

#include <gtest/gtest.h>

#include <algorithm>

namespace ord {
namespace {

using namespace std::string_literals;

const UsageNames names{.commands = {"save"}, .articles = {"pdfs"}};

TEST(Usage, TakesWhatTheListAllows) {
    EXPECT_EQ(usage_values("file_open", {{"language", "cpp"s}, {"size", "<10 KB"s}}, names),
              R"({"language":"cpp","size":"<10 KB"})");
    EXPECT_EQ(usage_values("folder_open", {}, names), "{}");
    EXPECT_EQ(usage_values("git_blame", {{"on", true}}, names), R"({"on":true})");
    EXPECT_EQ(usage_values("help_command", {{"command", "save"s}, {"ran", false}}, names),
              R"({"command":"save","ran":false})");
    EXPECT_EQ(usage_values("shortcut_change", {{"kind", "reset_all"s}}, names),
              R"({"kind":"reset_all"})");
}

TEST(Usage, RefusesEverythingElse) {
    EXPECT_FALSE(usage_values("secret", {}, names));
    EXPECT_FALSE(usage_values("folder_open", {{"name", "secret"s}}, names));
    EXPECT_FALSE(usage_values("file_open", {{"language", "secret"s}, {"size", "<10 KB"s}}, names));
    EXPECT_FALSE(usage_values("file_open", {{"language", "cpp"s}}, names));
    EXPECT_FALSE(usage_values("git_blame", {{"on", "secret"s}}, names));
    EXPECT_FALSE(usage_values("git_blame", {{"on", true}, {"on", true}}, names));
    EXPECT_FALSE(usage_values("help_command", {{"command", "secret"s}, {"ran", true}}, names));
    // An unknown format is only "other", never its own name.
    EXPECT_EQ(usage_values("viewer_open", {{"kind", "picture"s}, {"format", "secret"s}}, names),
              R"({"kind":"picture","format":"other"})");
    EXPECT_FALSE(usage_values("viewer_open", {{"kind", "a|b"s}, {"format", "png"s}}, names));
    EXPECT_FALSE(
        usage_values("viewer_open", {{"kind", "picture|media"s}, {"format", "png"s}}, names));
}

TEST(Usage, SizesAreClasses) {
    EXPECT_EQ(size_class(0), "<10 KB");
    EXPECT_EQ(size_class(10'000), "10-100 KB");
    EXPECT_EQ(size_class(999'999), "100 KB-1 MB");
    EXPECT_EQ(size_class(1'000'000), "1-10 MB");
    EXPECT_EQ(size_class(1U << 31U), ">10 MB");
}

TEST(Usage, SearchesOfTheHelpWithoutPersonalThings) {
    EXPECT_EQ(reportable_query("  split view "), "split view");
    EXPECT_EQ(reportable_query("Öppna fil"), "Öppna fil");
    EXPECT_EQ(reportable_query("ctrl+shift+p"), "ctrl+shift+p");
    EXPECT_EQ(reportable_query("utf-16"), "utf-16");
    for (const char* personal :
         {"", "  ", "ann@example.com", "/home/ann", "~/notes", "C:\\Users", "letter.txt",
          "server.example.com", "server:2222", "555 0123 99", "19800101", "aB3dE5fG7h", "my_file",
          "sk-abcdefghijklmnopqrstuvwxyzabcdefghijklmnop", "two\nlines"}) {
        EXPECT_FALSE(reportable_query(personal)) << personal;
    }
    std::string words;
    for (int i = 0; i < 60; ++i) {
        words += "å ";
    }
    EXPECT_EQ(reportable_query(words)->size(), 150U); // 100 characters
}

TEST(Usage, NamesAreThereOnce) {
    for (const UsageEvent& event : usage_events()) {
        EXPECT_EQ(std::ranges::count(usage_events(), event.name, &UsageEvent::name), 1);
        for (const UsageProperty& property : event.properties) {
            EXPECT_EQ(property.kind == UsageProperty::Kind::OneOf, !property.words.empty());
        }
    }
}

} // namespace
} // namespace ord
