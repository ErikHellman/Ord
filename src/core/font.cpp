// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "font.h"

#include "charset.h"
#include "library.h"
#include "utf8.h"

#include <dlfcn.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H
#include FT_SFNT_NAMES_H
#include FT_TRUETYPE_TABLES_H
#include FT_TRUETYPE_IDS_H
#include <hb.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <ranges>
#include <utility>

namespace ord {
namespace {

constexpr int most_fonts = 256;
constexpr float positions = 64; // for each unit of FreeType and HarfBuzz

struct FreeType {
    Library library{"libfreetype.so.6"};
    decltype(FT_Init_FreeType)* init = nullptr;
    decltype(FT_Done_FreeType)* done = nullptr;
    decltype(FT_New_Memory_Face)* new_face = nullptr;
    decltype(FT_Done_Face)* done_face = nullptr;
    decltype(FT_Load_Glyph)* load_glyph = nullptr;
    decltype(FT_Get_Char_Index)* char_index = nullptr;
    decltype(FT_Get_First_Char)* first_char = nullptr;
    decltype(FT_Get_Next_Char)* next_char = nullptr;
    decltype(FT_Get_Sfnt_Name_Count)* name_count = nullptr;
    decltype(FT_Get_Sfnt_Name)* name = nullptr;
    decltype(FT_Load_Sfnt_Table)* table = nullptr;
    decltype(FT_Outline_Decompose)* decompose = nullptr;
    decltype(FT_Select_Size)* select_size = nullptr;
    decltype(FT_Get_Kerning)* kerning = nullptr;

    FreeType() {
        library.find(init, "FT_Init_FreeType");
        library.find(done, "FT_Done_FreeType");
        library.find(new_face, "FT_New_Memory_Face");
        library.find(done_face, "FT_Done_Face");
        library.find(load_glyph, "FT_Load_Glyph");
        library.find(char_index, "FT_Get_Char_Index");
        library.find(first_char, "FT_Get_First_Char");
        library.find(next_char, "FT_Get_Next_Char");
        library.find(name_count, "FT_Get_Sfnt_Name_Count");
        library.find(name, "FT_Get_Sfnt_Name");
        library.find(table, "FT_Load_Sfnt_Table");
        library.find(decompose, "FT_Outline_Decompose");
        library.find(select_size, "FT_Select_Size");
        library.find(kerning, "FT_Get_Kerning");
    }
};

const FreeType& free_type() {
    static const FreeType all;
    return all;
}

struct HarfBuzz {
    Library library{"libharfbuzz.so.0"};
    decltype(hb_blob_create)* new_blob = nullptr;
    decltype(hb_face_create_for_tables)* new_face = nullptr;
    decltype(hb_face_set_upem)* set_units = nullptr;
    decltype(hb_face_destroy)* free_face = nullptr;
    decltype(hb_font_create)* new_font = nullptr;
    decltype(hb_font_set_var_named_instance)* set_instance = nullptr;
    decltype(hb_font_destroy)* free_font = nullptr;
    decltype(hb_buffer_create)* new_buffer = nullptr;
    decltype(hb_buffer_destroy)* free_buffer = nullptr;
    decltype(hb_buffer_add_utf8)* add = nullptr;
    decltype(hb_buffer_guess_segment_properties)* guess = nullptr;
    decltype(hb_shape)* shape = nullptr;
    decltype(hb_buffer_get_glyph_infos)* infos = nullptr;
    decltype(hb_buffer_get_glyph_positions)* places = nullptr;

    HarfBuzz() {
        library.find(new_blob, "hb_blob_create");
        library.find(new_face, "hb_face_create_for_tables");
        library.find(set_units, "hb_face_set_upem");
        library.find(free_face, "hb_face_destroy");
        library.find(new_font, "hb_font_create");
        library.find(set_instance, "hb_font_set_var_named_instance");
        library.find(free_font, "hb_font_destroy");
        library.find(new_buffer, "hb_buffer_create");
        library.find(free_buffer, "hb_buffer_destroy");
        library.find(add, "hb_buffer_add_utf8");
        library.find(guess, "hb_buffer_guess_segment_properties");
        library.find(shape, "hb_shape");
        library.find(infos, "hb_buffer_get_glyph_infos");
        library.find(places, "hb_buffer_get_glyph_positions");
    }
};

const HarfBuzz& harf_buzz() {
    static const HarfBuzz all;
    return all;
}

// The table of the font as it is after decompression
hb_blob_t* table_of(hb_face_t* /*face*/, hb_tag_t tag, void* from) {
    const auto face = static_cast<FT_Face>(from);
    FT_ULong size = 0;
    if (free_type().table(face, tag, 0, nullptr, &size) != 0 || size == 0) {
        return nullptr;
    }
    auto bytes = std::make_unique<std::vector<FT_Byte>>(size);
    if (free_type().table(face, tag, 0, bytes->data(), &size) != 0) {
        return nullptr;
    }
    const auto* const data = reinterpret_cast<const char*>(bytes->data()); // NOLINT
    std::vector<FT_Byte>* const owner = bytes.release();
    return harf_buzz().new_blob(
        data, static_cast<unsigned>(size), HB_MEMORY_MODE_READONLY, owner,
        [](void* each) { delete static_cast<std::vector<FT_Byte>*>(each); });
}

std::string trimmed(std::string text) {
    std::ranges::replace(text, '\r', '\n');
    const std::size_t begin = text.find_first_not_of(" \n\t");
    const std::size_t end = text.find_last_not_of(" \n\t");
    return begin == std::string::npos ? std::string() : text.substr(begin, end - begin + 1);
}

} // namespace

struct Font::Parts {
    std::string bytes;
    FT_Library library = nullptr;
    FT_Face face = nullptr;
    hb_font_t* shaper = nullptr;
    float units = 1000;

    ~Parts() {
        if (shaper != nullptr) {
            harf_buzz().free_font(shaper);
        }
        if (face != nullptr) {
            free_type().done_face(face);
        }
        if (library != nullptr) {
            free_type().done(library);
        }
    }
    // Of a font with variations: its named styles, such as Light and Bold
    int instances() const {
        return face->num_faces == 1
                   ? static_cast<int>((static_cast<unsigned long>(face->style_flags) >> 16U) &
                                      0x7FFFU)
                   : 0;
    }
    bool open(std::string_view from, int index) {
        const FreeType& with = free_type();
        const auto load = [&](FT_Long number) {
            return with.new_face(library, reinterpret_cast<const FT_Byte*>(from.data()), // NOLINT
                                 static_cast<FT_Long>(from.size()), number, &face) == 0;
        };
        if (!with.library || with.init(&library) != 0 || !load(0)) {
            return false;
        }
        const int styles = instances();
        if (index == 0 && styles == 0) {
            return true;
        }
        with.done_face(std::exchange(face, nullptr));
        return load(styles > 0 ? FT_Long{index + 1} * 0x10000 : FT_Long{index});
    }
};

Font::Font(std::unique_ptr<Parts> parts) : parts_(std::move(parts)) {}
Font::~Font() = default;

int Font::count(std::string_view bytes) {
    Parts parts;
    return parts.open(bytes, 0)
               ? static_cast<int>(std::clamp<FT_Long>(
                     std::max<FT_Long>(parts.face->num_faces, parts.instances()), 1, most_fonts))
               : 0;
}

std::string Font::name_of(std::string_view bytes, int index) {
    Parts parts;
    if (!parts.open(bytes, index) || parts.face->family_name == nullptr) {
        return {};
    }
    std::string name = parts.face->family_name;
    if (parts.face->style_name != nullptr) {
        name += std::string(" ") + parts.face->style_name;
    }
    return to_utf8(name, "UTF-8");
}

std::unique_ptr<Font> Font::open(std::string bytes, int index) {
    auto parts = std::make_unique<Parts>();
    parts->bytes = std::move(bytes);
    if (!parts->open(parts->bytes, index)) {
        return nullptr;
    }
    const FT_Face face = parts->face;
    if (face->units_per_EM > 0) {
        parts->units = static_cast<float>(face->units_per_EM);
    } else if (face->num_fixed_sizes > 0) { // only pictures
        parts->units = static_cast<float>(face->available_sizes[0].y_ppem) / positions;
    }
    if (const HarfBuzz& with = harf_buzz(); with.library && FT_IS_SFNT(face)) {
        hb_face_t* const tables = with.new_face(table_of, face, nullptr);
        with.set_units(tables, static_cast<unsigned>(parts->units));
        parts->shaper = with.new_font(tables); // in the units of the font
        with.free_face(tables);
        if (parts->instances() > 0) {
            with.set_instance(parts->shaper, static_cast<unsigned>(index));
        }
    }
    std::unique_ptr<Font> font(new Font(std::move(parts)));
    if (FT_IS_SCALABLE(face) && face->ascender > 0) {
        font->ascent = std::min(static_cast<float>(face->ascender) / font->parts_->units, 3.0F);
        font->descent =
            std::clamp(static_cast<float>(-face->descender) / font->parts_->units, 0.0F, 3.0F);
    }
    font->read_names();
    font->read_characters();
    font->find_sample();
    return font;
}

void Font::read_names() {
    const FT_Face face = parts_->face;
    const auto text = [](const char* name) {
        return name != nullptr ? to_utf8(name, "UTF-8") : std::string();
    };
    family = text(face->family_name);
    style = text(face->style_name);

    const std::array<std::pair<unsigned, std::string*>, 6> wanted{{{0, &copyright},
                                                                   {5, &version},
                                                                   {9, &designer},
                                                                   {13, &license},
                                                                   {14, &license_link},
                                                                   {19, &sample}}};
    std::array<int, 6> quality{};
    const unsigned count = std::min(free_type().name_count(face), 4096U);
    for (unsigned i = 0; i < count; ++i) {
        FT_SfntName name{};
        if (free_type().name(face, i, &name) != 0 || name.string == nullptr) {
            continue;
        }
        const auto* const found = std::ranges::find(wanted, unsigned{name.name_id},
                                                    &std::pair<unsigned, std::string*>::first);
        if (found == wanted.end()) {
            continue;
        }
        const std::string_view bytes(reinterpret_cast<const char*>(name.string), // NOLINT
                                     std::min<std::size_t>(name.string_len, 20'000));
        const bool unicode = name.platform_id == TT_PLATFORM_MICROSOFT ||
                             name.platform_id == TT_PLATFORM_APPLE_UNICODE;
        const int rank = name.platform_id == TT_PLATFORM_MICROSOFT &&
                                 name.language_id == TT_MS_LANGID_ENGLISH_UNITED_STATES
                             ? 3
                         : unicode ? 2
                                   : 1;
        int& now = quality[static_cast<std::size_t>(found - wanted.begin())];
        if (rank > now) {
            now = rank;
            *found->second = trimmed(to_utf8(bytes, unicode ? "UTF-16BE" : "MACINTOSH"));
        }
    }
}

void Font::read_characters() {
    FT_UInt glyph = 0;
    FT_ULong character = free_type().first_char(parts_->face, &glyph);
    while (glyph != 0 && characters.size() < 200'000) {
        if (character >= 0x20 && character <= 0x10FFFF &&
            (character < 0xD800 || character > 0xDFFF)) {
            characters.push_back(static_cast<char32_t>(character));
        }
        character = free_type().next_char(parts_->face, character, &glyph);
    }
}

void Font::find_sample() {
    const auto shows = [this](std::string_view text) {
        for (std::size_t i = 0; i < text.size();) {
            const auto [character, size] = utf8::decode(text, i);
            if (character != ' ' && !std::ranges::binary_search(characters, character)) {
                return false;
            }
            i += size;
        }
        return true;
    };
    std::ranges::sort(characters);
    if (const std::size_t line = sample.find('\n'); line != std::string::npos) {
        sample.resize(line);
    }
    if (!sample.empty() && sample.size() < 200 && shows(sample)) {
        return;
    }
    // Each has all or many letters of its script.
    for (const std::string_view text :
         {std::string_view("The quick brown fox jumps over the lazy dog"),
          std::string_view("Съешь ещё этих мягких французских булок"),
          std::string_view("Ξεσκεπάζω την ψυχοφθόρα βδελυγμία"),
          std::string_view("نص حكيم له سر قاطع وذو شأن عظيم"),
          std::string_view("דג סקרן שט בים מאוכזב ולפתע מצא חברה"),
          std::string_view("ऋषियों को सताने वाले दुष्ट राक्षसों"),
          std::string_view("เป็นมนุษย์สุดประเสริฐเลิศคุณค่า"),
          std::string_view("다람쥐 헌 쳇바퀴에 타고파"),
          std::string_view("いろはにほへとちりぬるを"), std::string_view("天地玄黃宇宙洪荒")}) {
        if (shows(text)) {
            sample = text;
            return;
        }
    }
    sample.clear(); // a font of symbols: the first ones that have a look
    std::size_t count = 0;
    for (const char32_t character : characters) {
        if (character > 0x20 && character != 0xA0 && character != 0xAD) {
            utf8::append(sample, character);
            if (++count == 24) {
                break;
            }
        }
    }
}

Font::Line Font::lay_out(std::string_view text) const {
    Line line;
    if (parts_->shaper != nullptr) {
        const HarfBuzz& with = harf_buzz();
        hb_buffer_t* const buffer = with.new_buffer();
        with.add(buffer, text.data(), static_cast<int>(text.size()), 0,
                 static_cast<int>(text.size()));
        with.guess(buffer);
        with.shape(parts_->shaper, buffer, nullptr, 0);
        unsigned count = 0;
        const hb_glyph_info_t* const infos = with.infos(buffer, &count);
        const hb_glyph_position_t* const places = with.places(buffer, &count);
        for (unsigned i = 0; i < count; ++i) {
            const auto scaled = [this](hb_position_t value) {
                return static_cast<float>(value) / parts_->units;
            };
            line.glyphs.push_back({.number = infos[i].codepoint, // now the number of the glyph
                                   .x = line.width + scaled(places[i].x_offset),
                                   .y = -scaled(places[i].y_offset)});
            line.width += scaled(places[i].x_advance);
        }
        with.free_buffer(buffer);
        return line;
    }
    const FreeType& with = free_type();
    FT_UInt before = 0;
    for (std::size_t i = 0; i < text.size();) {
        const auto [character, size] = utf8::decode(text, i);
        i += size;
        const FT_UInt glyph = with.char_index(parts_->face, character);
        FT_Vector kerning{};
        if (before != 0 &&
            with.kerning(parts_->face, before, glyph, FT_KERNING_UNSCALED, &kerning) == 0) {
            line.width += static_cast<float>(kerning.x) / parts_->units;
        }
        line.glyphs.push_back({.number = glyph, .x = line.width, .y = 0});
        if (with.load_glyph(parts_->face, glyph, FT_LOAD_NO_SCALE) == 0) {
            line.width += static_cast<float>(parts_->face->glyph->advance.x) / parts_->units;
        }
        before = glyph;
    }
    return line;
}

std::vector<Font::Step> Font::outline(std::uint32_t glyph) const {
    struct Target {
        std::vector<Step> steps;
        float units;
        float x(const FT_Vector* at) const { return static_cast<float>(at->x) / units; }
        float y(const FT_Vector* at) const { return -static_cast<float>(at->y) / units; }
    } target{.steps = {}, .units = parts_->units};
    if (!FT_IS_SCALABLE(parts_->face) ||
        free_type().load_glyph(parts_->face, glyph, FT_LOAD_NO_SCALE | FT_LOAD_NO_BITMAP) != 0 ||
        parts_->face->glyph->format != FT_GLYPH_FORMAT_OUTLINE) {
        return {};
    }
    static constexpr FT_Outline_Funcs functions{
        .move_to =
            [](const FT_Vector* end, void* user) {
                auto* const all = static_cast<Target*>(user);
                all->steps.push_back(
                    {.kind = Step::Kind::Move, .x = all->x(end), .y = all->y(end)});
                return 0;
            },
        .line_to =
            [](const FT_Vector* end, void* user) {
                auto* const all = static_cast<Target*>(user);
                all->steps.push_back(
                    {.kind = Step::Kind::Line, .x = all->x(end), .y = all->y(end)});
                return 0;
            },
        .conic_to =
            [](const FT_Vector* control, const FT_Vector* end, void* user) {
                auto* const all = static_cast<Target*>(user);
                all->steps.push_back({.kind = Step::Kind::Quadratic,
                                      .x = all->x(end),
                                      .y = all->y(end),
                                      .x1 = all->x(control),
                                      .y1 = all->y(control)});
                return 0;
            },
        .cubic_to =
            [](const FT_Vector* first, const FT_Vector* second, const FT_Vector* end, void* user) {
                auto* const all = static_cast<Target*>(user);
                all->steps.push_back({.kind = Step::Kind::Cubic,
                                      .x = all->x(end),
                                      .y = all->y(end),
                                      .x1 = all->x(first),
                                      .y1 = all->y(first),
                                      .x2 = all->x(second),
                                      .y2 = all->y(second)});
                return 0;
            },
        .shift = 0,
        .delta = 0};
    free_type().decompose(&parts_->face->glyph->outline, &functions, &target);
    return std::move(target.steps);
}

Font::Picture Font::picture(std::uint32_t glyph) const {
    const FT_Face face = parts_->face;
    if (!FT_HAS_FIXED_SIZES(face)) {
        return {};
    }
    int best = 0;
    for (int i = 1; i < face->num_fixed_sizes; ++i) {
        if (face->available_sizes[i].y_ppem > face->available_sizes[best].y_ppem) {
            best = i;
        }
    }
    if (free_type().select_size(face, best) != 0 ||
        free_type().load_glyph(face, glyph, FT_LOAD_COLOR | FT_LOAD_RENDER) != 0) {
        return {};
    }
    const FT_Bitmap& bitmap = face->glyph->bitmap;
    if (bitmap.pixel_mode != FT_PIXEL_MODE_BGRA || bitmap.buffer == nullptr ||
        bitmap.width > 4096 || bitmap.rows > 4096) {
        return {};
    }
    const float scale =
        positions / static_cast<float>(std::max<FT_Pos>(face->available_sizes[best].y_ppem, 1));
    Picture result{.width = static_cast<int>(bitmap.width),
                   .height = static_cast<int>(bitmap.rows),
                   .pixels = {},
                   .left = static_cast<float>(face->glyph->bitmap_left) * scale,
                   .top = -static_cast<float>(face->glyph->bitmap_top) * scale,
                   .scale = scale};
    const std::size_t row = std::size_t{bitmap.width} * 4;
    result.pixels.resize(row * bitmap.rows);
    for (std::size_t y = 0; y < bitmap.rows; ++y) {
        const unsigned char* const from =
            bitmap.buffer + (static_cast<std::ptrdiff_t>(y) * bitmap.pitch);
        std::copy_n(from, row, result.pixels.begin() + static_cast<std::ptrdiff_t>(y * row));
    }
    return result;
}

bool is_font(std::string_view first) {
    using namespace std::string_view_literals;
    return std::ranges::any_of(
        std::array{"\0\1\0\0\0"sv, "true\0"sv, "OTTO"sv, "ttcf"sv, "wOFF"sv, "wOF2"sv},
        [first](std::string_view each) { return first.starts_with(each); });
}

std::string character_name(char32_t character) {
    using Name = int(std::int32_t, int, char*, std::int32_t, int*);
    // Qt has loaded ICU, whose functions have its version in their names.
    static Name* const name = [] {
        for (int version = 99; version >= 60; --version) {
            const std::string function = "u_charName_" + std::to_string(version);
            if (void* const found = dlsym(RTLD_DEFAULT, function.c_str()); found != nullptr) {
                return reinterpret_cast<Name*>(found); // NOLINT(*-reinterpret-cast)
            }
        }
        return static_cast<Name*>(nullptr);
    }();
    if (name == nullptr) {
        return {};
    }
    std::array<char, 200> text{};
    int error = 0;
    const int size = name(static_cast<std::int32_t>(character), 0, text.data(),
                          static_cast<std::int32_t>(text.size() - 1), &error);
    return error <= 0 && size > 0 ? std::string(text.data()) : std::string();
}

} // namespace ord
