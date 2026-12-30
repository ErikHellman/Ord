// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/default_apps.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <sstream>

using namespace ord;

namespace {

class DefaultAppsTest : public testing::Test {
protected:
    void SetUp() override {
        std::filesystem::remove_all(folder);
        put("apps/kate.desktop", "[Desktop Action x]\nName=No\n[Desktop Entry]\nName=Kate\n");
        put("apps/ord.desktop", "[Desktop Entry]\nName[sv]=Ord sv\nName=Ord\n");
        put("apps/kde/draw.desktop", "[Desktop Entry]\nName=Draw\n");
        put("apps/mimeinfo.cache", "[MIME Cache]\ntext/css=gone.desktop;kate.desktop;\n");
    }
    void put(const std::string& name, const std::string& content) const {
        std::filesystem::create_directories((folder / name).parent_path());
        std::ofstream(folder / name) << content;
    }
    std::string get(const std::string& name) const {
        std::ostringstream out;
        out << std::ifstream(folder / name).rdbuf();
        return out.str();
    }
    std::filesystem::path folder = std::filesystem::path(testing::TempDir()) / "ord_default_apps" /
                                   testing::UnitTest::GetInstance()->current_test_info()->name();
    DefaultApps apps{{.lists = {folder / "gnome-mimeapps.list", folder / "mimeapps.list",
                                folder / "etc/mimeapps.list"},
                      .user_lists = {folder / "gnome-mimeapps.list", folder / "mimeapps.list"},
                      .applications = {folder / "apps"}}};
};

TEST_F(DefaultAppsTest, FindsTheAppOfAType) {
    put("etc/mimeapps.list", "[Default Applications]\ntext/plain=kate.desktop\n");
    put("mimeapps.list",
        "[Default Applications]\ntext/plain=gone.desktop\nimage/png=kde-draw.desktop;\n");
    EXPECT_EQ(apps.app_of("text/plain"), "kate.desktop"); // the first one is not installed
    EXPECT_EQ(apps.app_of("text/css"), "kate.desktop");
    EXPECT_EQ(apps.app_of("text/other"), "");
    EXPECT_EQ(apps.name_of(apps.app_of("image/png")), "Draw");
    EXPECT_EQ(apps.name_of("ord.desktop"), "Ord");
    EXPECT_EQ(apps.name_of("gone.desktop"), "gone.desktop");
    EXPECT_FALSE(apps.is_installed("../apps/ord.desktop"));
}

TEST_F(DefaultAppsTest, ChoosesAndGivesBack) {
    const std::string before = "# mine\n[Added Associations]\ntext/css=x.desktop\n\n"
                               "[Default Applications]\ntext/plain=kate.desktop\n\n[Other]\na=b\n";
    put("mimeapps.list", before);
    put("gnome-mimeapps.list", "[Default Applications]\ntext/plain=kate.desktop\n");
    const std::string plain = apps.choice_for("text/plain");
    const std::string css = apps.choice_for("text/css");
    EXPECT_EQ(plain, "kate.desktop");
    EXPECT_EQ(css, "");
    ASSERT_TRUE(apps.choose({{"text/plain", "ord.desktop"}, {"text/css", "ord.desktop"}}));
    EXPECT_EQ(apps.app_of("text/plain"), "ord.desktop");
    EXPECT_EQ(apps.app_of("text/css"), "ord.desktop");
    EXPECT_FALSE(get("gnome-mimeapps.list").contains("css"));
    ASSERT_TRUE(apps.choose({{"text/plain", plain}, {"text/css", css}}));
    EXPECT_EQ(get("mimeapps.list"), before);
}

TEST_F(DefaultAppsTest, MakesTheFile) {
    ASSERT_TRUE(apps.choose({{"text/plain", "ord.desktop"}}));
    EXPECT_EQ(get("mimeapps.list"), "[Default Applications]\ntext/plain=ord.desktop\n");
    EXPECT_FALSE(std::filesystem::exists(folder / "gnome-mimeapps.list"));
}

} // namespace
