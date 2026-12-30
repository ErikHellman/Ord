// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "media_viewer.h"

#include <gtest/gtest.h>

namespace ord {
namespace {

class VideoZoom : public testing::Test {
protected:
    // A wide picture in a page: 800 × 400 in 800 × 600
    void SetUp() override { video.setRoom({800, 600}, {800, 400}); }
    MediaViewer video{"/nowhere/v.mp4", "MP4"};
};

TEST_F(VideoZoom, KeepsThePointBelowThePointer) {
    video.zoomAt({200, 0}, 2);
    EXPECT_DOUBLE_EQ(video.zoom(), 2);
    // What was at 200 is now at 400 from the middle of the picture, which moved by -200.
    EXPECT_EQ(video.offset(), QPointF(-200, 0));
    video.zoomAt({200, 0}, 0.5);
    EXPECT_EQ(video.offset(), QPointF(0, 0));
}

TEST_F(VideoZoom, IsNeverSmallerThanThePageNorHuge) {
    video.zoomAt({}, 0.1);
    EXPECT_DOUBLE_EQ(video.zoom(), 1);
    video.zoomAt({}, 1000);
    EXPECT_DOUBLE_EQ(video.zoom(), 16);
}

TEST_F(VideoZoom, ShowsNoEmptyEdge) {
    video.moveBy({50, 50});
    EXPECT_EQ(video.offset(), QPointF(0, 0));
    video.zoomAt({}, 2);
    video.moveBy({5000, -5000}); // 1600 × 800 in 800 × 600
    EXPECT_EQ(video.offset(), QPointF(400, -100));
    video.setRoom({1600, 900}, {1600, 800}); // a larger window
    EXPECT_EQ(video.offset(), QPointF(400, -100));
    video.fit();
    EXPECT_EQ(video.offset(), QPointF(0, 0));
    EXPECT_DOUBLE_EQ(video.zoom(), 1);
}

TEST_F(VideoZoom, FollowsTheKeys) {
    EXPECT_TRUE(video.run(CommandId::ZoomIn));
    EXPECT_DOUBLE_EQ(video.zoom(), 1.25);
    EXPECT_TRUE(video.run(CommandId::ZoomOut));
    EXPECT_TRUE(video.run(CommandId::ZoomIn));
    EXPECT_TRUE(video.run(CommandId::ZoomReset));
    EXPECT_DOUBLE_EQ(video.zoom(), 1);
}

TEST(SoundZoom, IsThatOfTheText) {
    MediaViewer sound("/nowhere/s.mp3", "MP3");
    EXPECT_FALSE(sound.run(CommandId::ZoomIn));
    sound.zoomAt({}, 2);
    EXPECT_DOUBLE_EQ(sound.zoom(), 1);
}

} // namespace
} // namespace ord
