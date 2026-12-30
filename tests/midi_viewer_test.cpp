// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "midi_viewer.h"

#include <QDeadlineTimer>
#include <QGuiApplication>

#include <gtest/gtest.h>

using namespace ord;
using namespace Qt::StringLiterals;

TEST(MidiViewers, ShowFactsAndSeek) {
    MidiViewer viewer(ORD_SAMPLES "/fuzz/seeds/midi");
    const QDeadlineTimer end(5000);
    while (viewer.facts().isEmpty() && !end.hasExpired()) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    EXPECT_EQ(viewer.title(), "Song"_L1);
    EXPECT_NEAR(viewer.duration(), 3900, 1);
    ASSERT_EQ(viewer.facts().size(), 4);
    EXPECT_EQ(viewer.facts()[0].toMap()["value"_L1], "0:04"_L1);
    EXPECT_EQ(viewer.facts()[3].toMap()["value"_L1], u"Violin · 2 notes"_s);
    viewer.seek(2000);
    EXPECT_EQ(viewer.position(), 2000);
    viewer.seek(1e9);
    EXPECT_EQ(viewer.position(), viewer.duration());
    EXPECT_FALSE(viewer.isPlaying());
}
