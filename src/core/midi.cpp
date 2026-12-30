// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/midi.h"

#include "core/charset.h"
#include "core/utf8.h"

#include <algorithm>
#include <array>
#include <map>
#include <utility>

namespace ord {
namespace {

using namespace std::string_view_literals;

constexpr std::size_t most_tracks = 1000;
constexpr std::size_t most_tempos = 100'000;
constexpr std::size_t longest_name = 200;

// The 128 sounds of General MIDI
constexpr std::array instruments{"Acoustic Grand Piano"sv,
                                 "Bright Acoustic Piano"sv,
                                 "Electric Grand Piano"sv,
                                 "Honky-tonk Piano"sv,
                                 "Electric Piano 1"sv,
                                 "Electric Piano 2"sv,
                                 "Harpsichord"sv,
                                 "Clavinet"sv,
                                 "Celesta"sv,
                                 "Glockenspiel"sv,
                                 "Music Box"sv,
                                 "Vibraphone"sv,
                                 "Marimba"sv,
                                 "Xylophone"sv,
                                 "Tubular Bells"sv,
                                 "Dulcimer"sv,
                                 "Drawbar Organ"sv,
                                 "Percussive Organ"sv,
                                 "Rock Organ"sv,
                                 "Church Organ"sv,
                                 "Reed Organ"sv,
                                 "Accordion"sv,
                                 "Harmonica"sv,
                                 "Tango Accordion"sv,
                                 "Nylon Guitar"sv,
                                 "Steel Guitar"sv,
                                 "Jazz Guitar"sv,
                                 "Clean Guitar"sv,
                                 "Muted Guitar"sv,
                                 "Overdriven Guitar"sv,
                                 "Distortion Guitar"sv,
                                 "Guitar Harmonics"sv,
                                 "Acoustic Bass"sv,
                                 "Fingered Bass"sv,
                                 "Picked Bass"sv,
                                 "Fretless Bass"sv,
                                 "Slap Bass 1"sv,
                                 "Slap Bass 2"sv,
                                 "Synth Bass 1"sv,
                                 "Synth Bass 2"sv,
                                 "Violin"sv,
                                 "Viola"sv,
                                 "Cello"sv,
                                 "Contrabass"sv,
                                 "Tremolo Strings"sv,
                                 "Pizzicato Strings"sv,
                                 "Orchestral Harp"sv,
                                 "Timpani"sv,
                                 "String Ensemble 1"sv,
                                 "String Ensemble 2"sv,
                                 "Synth Strings 1"sv,
                                 "Synth Strings 2"sv,
                                 "Choir Aahs"sv,
                                 "Voice Oohs"sv,
                                 "Synth Voice"sv,
                                 "Orchestra Hit"sv,
                                 "Trumpet"sv,
                                 "Trombone"sv,
                                 "Tuba"sv,
                                 "Muted Trumpet"sv,
                                 "French Horn"sv,
                                 "Brass Section"sv,
                                 "Synth Brass 1"sv,
                                 "Synth Brass 2"sv,
                                 "Soprano Sax"sv,
                                 "Alto Sax"sv,
                                 "Tenor Sax"sv,
                                 "Baritone Sax"sv,
                                 "Oboe"sv,
                                 "English Horn"sv,
                                 "Bassoon"sv,
                                 "Clarinet"sv,
                                 "Piccolo"sv,
                                 "Flute"sv,
                                 "Recorder"sv,
                                 "Pan Flute"sv,
                                 "Blown Bottle"sv,
                                 "Shakuhachi"sv,
                                 "Whistle"sv,
                                 "Ocarina"sv,
                                 "Square Lead"sv,
                                 "Sawtooth Lead"sv,
                                 "Calliope Lead"sv,
                                 "Chiff Lead"sv,
                                 "Charang Lead"sv,
                                 "Voice Lead"sv,
                                 "Fifths Lead"sv,
                                 "Bass and Lead"sv,
                                 "New Age Pad"sv,
                                 "Warm Pad"sv,
                                 "Polysynth Pad"sv,
                                 "Choir Pad"sv,
                                 "Bowed Pad"sv,
                                 "Metallic Pad"sv,
                                 "Halo Pad"sv,
                                 "Sweep Pad"sv,
                                 "Rain"sv,
                                 "Soundtrack"sv,
                                 "Crystal"sv,
                                 "Atmosphere"sv,
                                 "Brightness"sv,
                                 "Goblins"sv,
                                 "Echoes"sv,
                                 "Sci-fi"sv,
                                 "Sitar"sv,
                                 "Banjo"sv,
                                 "Shamisen"sv,
                                 "Koto"sv,
                                 "Kalimba"sv,
                                 "Bagpipe"sv,
                                 "Fiddle"sv,
                                 "Shanai"sv,
                                 "Tinkle Bell"sv,
                                 "Agogo"sv,
                                 "Steel Drums"sv,
                                 "Woodblock"sv,
                                 "Taiko Drum"sv,
                                 "Melodic Tom"sv,
                                 "Synth Drum"sv,
                                 "Reverse Cymbal"sv,
                                 "Guitar Fret Noise"sv,
                                 "Breath Noise"sv,
                                 "Seashore"sv,
                                 "Bird Tweet"sv,
                                 "Telephone Ring"sv,
                                 "Helicopter"sv,
                                 "Applause"sv,
                                 "Gunshot"sv};
static_assert(instruments.size() == 128);

class Reader {
public:
    explicit Reader(std::string_view bytes) : bytes_(bytes) {}
    bool good() const { return good_; }
    bool atEnd() const { return !good_ || bytes_.empty(); }
    std::uint8_t byte() {
        const std::string_view one = take(1);
        return one.empty() ? std::uint8_t{0} : static_cast<std::uint8_t>(one[0]);
    }
    std::uint8_t peek() const {
        return bytes_.empty() ? std::uint8_t{0} : static_cast<std::uint8_t>(bytes_[0]);
    }
    std::uint32_t number(int count) {
        std::uint32_t value = 0;
        for (int i = 0; i < count; ++i) {
            value = (value << 8U) | byte();
        }
        return value;
    }
    std::uint32_t length() { // of at most four parts with 7 bits
        std::uint32_t value = 0;
        for (int i = 0; i < 4; ++i) {
            const std::uint8_t part = byte();
            value = (value << 7U) | (part & 0x7FU);
            if ((part & 0x80U) == 0) {
                return value;
            }
        }
        good_ = false;
        return 0;
    }
    std::string_view take(std::size_t count) {
        good_ = good_ && count <= bytes_.size();
        if (!good_) {
            return {};
        }
        const std::string_view part = bytes_.substr(0, count);
        bytes_.remove_prefix(count);
        return part;
    }
    std::string_view upTo(std::size_t count) { return take(std::min(count, bytes_.size())); }

private:
    std::string_view bytes_;
    bool good_ = true;
};

std::string name_of(std::string_view bytes) {
    bytes = bytes.substr(0, longest_name);
    std::string name;
    if (is_utf8(bytes)) {
        name = bytes;
    } else {
        for (const char each : bytes) { // Latin 1, as most old files have
            utf8::append(name, static_cast<unsigned char>(each));
        }
    }
    std::ranges::replace_if(
        name, [](char each) { return static_cast<unsigned char>(each) < 0x20; }, ' ');
    const std::size_t begin = name.find_first_not_of(' ');
    return begin == std::string::npos ? std::string()
                                      : name.substr(begin, name.find_last_not_of(' ') + 1 - begin);
}

struct TrackResult {
    Midi::Track track;
    std::uint64_t end = 0;
};

TrackResult read_track(Reader in, std::map<std::uint64_t, std::uint32_t>& tempos) {
    TrackResult result;
    std::uint64_t tick = 0;
    std::uint8_t status = 0;
    while (!in.atEnd()) {
        tick += in.length();
        if ((in.peek() & 0x80U) != 0) {
            status = in.byte();
        } else if (status < 0x80 || status >= 0xF0) {
            break; // data without an event
        }
        if (status == 0xFF) {
            const std::uint8_t type = in.byte();
            const std::string_view data = in.take(in.length());
            if (!in.good() || type == 0x2F) { // the end
                break;
            }
            if (type == 3 && result.track.name.empty()) {
                result.track.name = name_of(data);
            } else if (type == 0x51 && data.size() == 3 && tempos.size() < most_tempos) {
                const std::uint32_t length = Reader(data).number(3);
                if (length > 0) {
                    tempos[tick] = length;
                }
            }
        } else if (status == 0xF0 || status == 0xF7) {
            in.take(in.length());
        } else if (status > 0xF0) {
            break; // not in a file
        } else {
            const std::uint8_t kind = status & 0xF0U;
            const std::uint8_t first = in.byte();
            const std::uint8_t second = kind == 0xC0 || kind == 0xD0 ? std::uint8_t{0} : in.byte();
            if (kind == 0x90 && second > 0) {
                ++result.track.notes;
                if (result.track.instrument.empty()) {
                    result.track.instrument = (status & 0x0FU) == 9 ? "Drums" : instruments[0];
                }
            } else if (kind == 0xC0 && result.track.notes == 0 && (status & 0x0FU) != 9) {
                result.track.instrument = instruments.at(first & 0x7FU);
            }
        }
        if (in.good()) {
            result.end = tick;
        }
    }
    return result;
}

} // namespace

double Midi::seconds_at(std::uint64_t tick) const {
    const auto after = std::ranges::upper_bound(tempos, tick, {}, &Tempo::tick);
    const Tempo& tempo = *std::prev(after);
    return tempo.seconds + (static_cast<double>(tick - tempo.tick) * tempo.seconds_per_tick);
}

std::uint64_t Midi::tick_at(double second) const {
    const auto after = std::ranges::upper_bound(tempos, std::max(0.0, second), {}, &Tempo::seconds);
    const Tempo& tempo = *std::prev(after);
    const double more = (std::max(0.0, second) - tempo.seconds) / tempo.seconds_per_tick;
    return std::min(ticks,
                    tempo.tick + static_cast<std::uint64_t>(std::clamp(more + 0.5, 0.0, 1e15)));
}

std::optional<Midi> read_midi(std::string_view bytes) {
    Reader in(bytes);
    if (in.take(4) != "MThd") {
        return std::nullopt;
    }
    Reader head(in.take(in.number(4)));
    const std::uint32_t format = head.number(2);
    head.number(2);
    const std::uint32_t division = head.number(2);
    if (!head.good() || division == 0) {
        return std::nullopt;
    }
    Midi midi;
    std::map<std::uint64_t, std::uint32_t> tempos; // microseconds for a beat
    for (std::size_t i = 0; i < most_tracks && !in.atEnd(); ++i) {
        const std::string_view kind = in.take(4);
        const std::uint32_t size = in.number(4);
        const std::string_view content = in.good() ? in.upTo(size) : std::string_view();
        if (kind != "MTrk") {
            continue;
        }
        TrackResult read = read_track(Reader(content), tempos);
        midi.ticks = std::max(midi.ticks, read.end);
        // In the usual format the first track has the title and the tempo.
        if (i == 0 && format <= 1 && !read.track.name.empty()) {
            midi.title = read.track.name;
        }
        if (read.track.notes > 0 || (!read.track.name.empty() && i > 0)) {
            midi.tracks.push_back(std::move(read.track));
        }
    }
    if ((division & 0x8000U) != 0) { // frames in a second, and ticks in a frame
        const auto frames = static_cast<double>(256 - (division >> 8U));
        const double ticks = std::max(1U, division & 0xFFU);
        midi.tempos = {{.tick = 0, .seconds = 0, .seconds_per_tick = 1 / (frames * ticks)}};
    } else {
        constexpr std::uint32_t usual = 500'000;
        tempos.try_emplace(0, usual);
        double seconds = 0;
        for (const auto& [tick, length] : tempos) {
            if (!midi.tempos.empty()) {
                const Midi::Tempo& last = midi.tempos.back();
                seconds += static_cast<double>(tick - last.tick) * last.seconds_per_tick;
            }
            midi.tempos.push_back(
                {.tick = tick, .seconds = seconds, .seconds_per_tick = length / 1e6 / division});
        }
        midi.beats_per_minute = 60e6 / tempos.begin()->second;
        midi.tempo_changes = tempos.size() > 1;
    }
    midi.seconds = midi.seconds_at(midi.ticks);
    return midi;
}

} // namespace ord
