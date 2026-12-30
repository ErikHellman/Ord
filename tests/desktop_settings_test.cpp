// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "desktop_settings.h"

#include <gtest/gtest.h>

namespace ord {
namespace {

constexpr int minimize = static_cast<int>(TitleButton::Minimize);
constexpr int maximize = static_cast<int>(TitleButton::Maximize);
constexpr int close = static_cast<int>(TitleButton::Close);

TEST(ButtonLayout, ReadsBothSidesInOrder) {
    EXPECT_EQ(parse_button_layout(u"close,minimize:maximize"),
              (ButtonLayout{.left = {close, minimize}, .right = {maximize}}));
}

TEST(ButtonLayout, LeavesOutUnknownNames) {
    EXPECT_EQ(parse_button_layout(u"appmenu,icon:spacer,close"),
              (ButtonLayout{.left = {}, .right = {close}}));
}

TEST(ButtonLayout, AcceptsIncompleteValues) {
    EXPECT_EQ(parse_button_layout(u""), ButtonLayout());
    EXPECT_EQ(parse_button_layout(u":"), ButtonLayout());
    EXPECT_EQ(parse_button_layout(u"close"), (ButtonLayout{.left = {close}, .right = {}}));
}

TEST(DesktopSettings, FollowsMotionAndContrast) {
    DesktopSettings settings(DesktopSettings::Source::None);
    EXPECT_FALSE(settings.reducedMotion());
    settings.apply(QStringLiteral("org.gnome.desktop.interface"),
                   QStringLiteral("enable-animations"), false);
    EXPECT_TRUE(settings.reducedMotion());
    settings.apply(QStringLiteral("org.gnome.desktop.interface"),
                   QStringLiteral("enable-animations"), true);
    settings.apply(QStringLiteral("org.freedesktop.appearance"), QStringLiteral("reduced-motion"),
                   1U);
    EXPECT_TRUE(settings.reducedMotion());
    settings.apply(QStringLiteral("org.freedesktop.appearance"), QStringLiteral("contrast"), 1U);
    EXPECT_TRUE(settings.highContrast());
}

} // namespace
} // namespace ord
