// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "font_viewer.h"

#include <QClipboard>
#include <QDeadlineTimer>
#include <QGuiApplication>

#include <gtest/gtest.h>

using namespace ord;
using namespace Qt::StringLiterals;

TEST(FontViewers, SelectsACharacter) {
    FontViewer viewer(ORD_SAMPLES "/../assets/fonts/Nunito.ttf");
    const QDeadlineTimer end(5000);
    while (!viewer.isReady() && !end.hasExpired()) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    ASSERT_TRUE(viewer.isReady());
    EXPECT_EQ(viewer.title(), "Nunito"_L1);
    EXPECT_TRUE(viewer.subtitle().startsWith(u"Regular"));
    EXPECT_GT(viewer.characters(), 500);
    EXPECT_EQ(viewer.selectedCode(), QString());
    int place = 0;
    while (viewer.characterAt(place) != "A"_L1) {
        ++place;
    }
    viewer.setSelected(place);
    EXPECT_EQ(viewer.selectedCode(), "U+0041"_L1);
    EXPECT_EQ(viewer.selectedName(), "LATIN CAPITAL LETTER A"_L1);
    viewer.run(CommandId::Copy);
    EXPECT_EQ(QGuiApplication::clipboard()->text(), "A"_L1);
    viewer.setSelected(1'000'000);
    EXPECT_EQ(viewer.selected(), viewer.characters() - 1);
}
