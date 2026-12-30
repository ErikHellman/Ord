// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/midi.h"

#include <gtest/gtest.h>

using namespace ord;
using namespace std::string_literals;

namespace {

std::string chunk(const std::string& kind, const std::string& content) {
    const auto size = static_cast<char>(content.size());
    return kind + "\0\0\0"s + size + content;
}
const std::string head = chunk("MThd", "\0\1\0\2\0\x60"s); // 96 ticks for a beat
const std::string end = "\0\xFF\x2F\0"s;
// 100 beats in a minute, and after 4 beats 200
const std::string first = chunk("MTrk", "\0\xFF\3\4Song"s + "\0\xFF\x51\3\x09\x27\xC0"s +
                                            "\x83\0\xFF\x51\3\x04\x93\xE0"s + end);
// Two notes of a violin, the second one with the running status
const std::string second = chunk("MTrk", "\0\xFF\3\6Violin"s + "\0\xC0\x28"s + "\0\x90\x40\x40"s +
                                             "\x60\x40\0"s + "\x86\0\x43\x40"s + end);

} // namespace

TEST(MidiFiles, HaveATitleTracksAndALength) {
    const auto midi = read_midi(head + first + second);
    ASSERT_TRUE(midi);
    EXPECT_EQ(midi->title, "Song");
    ASSERT_EQ(midi->tracks.size(), 1U);
    EXPECT_EQ(midi->tracks[0].name, "Violin");
    EXPECT_EQ(midi->tracks[0].instrument, "Violin");
    EXPECT_EQ(midi->tracks[0].notes, 2U);
    EXPECT_NEAR(midi->beats_per_minute, 100, 0.01);
    EXPECT_TRUE(midi->tempo_changes);
    EXPECT_EQ(midi->ticks, 96U + 768U);
    // 4 beats of 0.6 seconds, 5 of 0.3
    EXPECT_NEAR(midi->seconds, 2.4 + 1.5, 0.001);
    EXPECT_EQ(midi->tick_at(midi->seconds_at(500)), 500U);
    EXPECT_EQ(midi->tick_at(1000), midi->ticks);
}

TEST(MidiFiles, DamageGivesWhatIsBeforeIt) {
    const std::string whole = head + first + second;
    for (std::size_t size = 0; size <= whole.size(); ++size) {
        const auto midi = read_midi(whole.substr(0, size));
        EXPECT_EQ(midi.has_value(), size >= head.size()) << size;
    }
    EXPECT_FALSE(read_midi("RIFF"));
    EXPECT_FALSE(read_midi(chunk("MThd", "\0\1\0\1\0\0"s))); // no ticks in a beat
}
