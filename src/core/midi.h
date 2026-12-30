// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ord {

// What a standard MIDI file has in it
struct Midi {
    struct Track {
        std::string name;       // UTF-8, can be empty
        std::string instrument; // of General MIDI, the first one of the track
        std::size_t notes = 0;
    };
    std::string title;
    std::vector<Track> tracks;     // only those with notes or a name
    double beats_per_minute = 120; // at the start
    bool tempo_changes = false;
    std::uint64_t ticks = 0; // the end
    double seconds = 0;

    double seconds_at(std::uint64_t tick) const;
    std::uint64_t tick_at(double second) const;

    // From each of these places on, another tempo
    struct Tempo {
        std::uint64_t tick = 0;
        double seconds = 0; // at that place
        double seconds_per_tick = 0;
    };
    std::vector<Tempo> tempos; // at least one, at 0
};
// Nothing if it is no MIDI file. A damaged one gives what is before the damage.
std::optional<Midi> read_midi(std::string_view bytes);

} // namespace ord
