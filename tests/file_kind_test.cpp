// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/animated_png.h"
#include "core/file_kind.h"

#include <gtest/gtest.h>

#include <string>

using namespace ord;
using namespace std::string_literals;

TEST(FileKind, KnowsPicturesByTheirFirstBytes) {
    EXPECT_EQ(picture_format("\x89PNG\r\n\x1a\n...."), "png");
    EXPECT_EQ(picture_format("\xFF\xD8\xFF\xE0"), "jpeg");
    EXPECT_EQ(picture_format("GIF89a...."), "gif");
    EXPECT_EQ(picture_format("RIFF\1\2\3\4WEBPVP8 "), "webp");
    EXPECT_EQ(picture_format("RIFF\1\2\3\4WAVEfmt "), "");
    EXPECT_EQ(picture_format("\0\0\0\x18"s + "ftypheic\0\0\0\0mif1heic"s), "heif");
    EXPECT_EQ(picture_format("\0\0\0\x1c"s + "ftypmif1\0\0\0\0mif1avifmiaf"s), "avif");
    EXPECT_EQ(picture_format("\0\0\0\x18"s + "ftypisom\0\0\0\0isommp42"s), "");
    EXPECT_EQ(picture_format("BM"s + std::string(40, '\0')), "bmp");
}

TEST(FileKind, OtherFilesAreNoPictures) {
    EXPECT_EQ(picture_format(""), "");
    EXPECT_EQ(picture_format("BMW is a car, and this is a text"), "");
    EXPECT_EQ(picture_format("%PDF-1.7\n"), "");
    EXPECT_EQ(picture_format(std::string(4096, '\0')), "");
    EXPECT_EQ(picture_format("PK\3\4"), "");
}

TEST(AnimatedPng, AStillOrBrokenFileIsNone) {
    EXPECT_FALSE(read_animated_png(""));
    EXPECT_FALSE(read_animated_png("\x89PNG\r\n\x1a\n"));
    EXPECT_FALSE(read_animated_png("\x89PNG\r\n\x1a\n" + std::string(100, 'x')));
}

TEST(FileKind, APdfIsNoText) {
    EXPECT_TRUE(is_pdf("%PDF-1.7\n1 0 obj"));
    EXPECT_FALSE(is_pdf("% PDF-1.7"));
}

TEST(FileKind, KnowsVideosAndSounds) {
    using namespace std::string_view_literals;
    EXPECT_EQ(media_format("\0\0\0\x20"
                           "ftypisom...."sv),
              "MPEG-4");
    EXPECT_EQ(media_format("\0\0\0\x14"
                           "ftypqt  ...."sv),
              "QuickTime");
    EXPECT_EQ(media_format("RIFF1234WAVEfmt "), "WAV");
    EXPECT_EQ(media_format("\xFF\xFB\x90\x64\0"sv), "MP3");
    EXPECT_EQ(media_format("\xFF\xF1\x50\x80\0"sv), "AAC");
    EXPECT_EQ(media_format("RIFF1234WEBPVP8 "), "");
    EXPECT_EQ(media_format("\xFF\xFE"
                           "a\0b\0"sv),
              ""); // a text in UTF-16
    EXPECT_EQ(media_format(""), "");
}
