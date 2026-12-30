// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ord {

// A font in a file, which the system does not know. Lengths are in units of its size, and y goes
// down from the baseline. Use one object on one thread at a time.
class Font {
public:
    struct Step {
        enum class Kind : std::uint8_t { Move, Line, Quadratic, Cubic };
        Kind kind;
        float x, y;                           // the end
        float x1 = 0, y1 = 0, x2 = 0, y2 = 0; // the control points
    };
    struct Picture { // of an emoji
        int width = 0;
        int height = 0;
        std::vector<std::uint8_t> pixels;   // BGRA, with the colors already multiplied by alpha
        float left = 0, top = 0, scale = 1; // the size of a pixel
    };
    struct Glyph {
        std::uint32_t number;
        float x, y;
    };
    struct Line {
        std::vector<Glyph> glyphs;
        float width = 0;
    };

    // How many fonts these bytes have, or styles of one font. 0 if it is no font.
    static int count(std::string_view bytes);
    static std::string name_of(std::string_view bytes, int index);
    static std::unique_ptr<Font> open(std::string bytes, int index);
    ~Font();
    Font(const Font&) = delete;
    Font& operator=(const Font&) = delete;

    std::string family;
    std::string style;
    std::string version;
    std::string designer;
    std::string license;
    std::string license_link;
    std::string copyright;
    std::string sample; // text that the font itself brings, or that shows its script
    std::vector<char32_t> characters;
    float ascent = 0.8F;
    float descent = 0.2F;

    // From the left to the right. Uses the rules of the font if HarfBuzz is there.
    Line lay_out(std::string_view text) const;
    // For the whole line, or only one glyph
    std::vector<Step> outline(std::uint32_t glyph) const;
    Picture picture(std::uint32_t glyph) const;

private:
    struct Parts;
    explicit Font(std::unique_ptr<Parts> parts);
    void read_names();
    void read_characters();
    void find_sample();
    std::unique_ptr<Parts> parts_;
};

// By its first bytes
bool is_font(std::string_view first);

// The name in Unicode, such as "LATIN SMALL LETTER A". Empty if ICU is not there.
std::string character_name(char32_t character);

} // namespace ord
