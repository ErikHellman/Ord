// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/pdf.h"
#include "core/pdf_file.h"

#include <array>
#include <cstdint>
#include <expected>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ord {

enum class PdfColor : std::uint8_t { Yellow, Green, Blue, Pink, Purple };
inline constexpr int pdf_colors = 5;
using PdfRgb = std::array<std::uint8_t, 3>;
// Of a highlight and the paper of a note, of a line, and of a text
PdfRgb pdf_fill(PdfColor color);
PdfRgb pdf_ink(PdfColor color);
PdfRgb pdf_text(PdfColor color);

struct PdfPoint {
    float x = 0;
    float y = 0;
    bool operator==(const PdfPoint&) const = default;
};

// Makes a smooth line from the places of a pointer. A new point changes only the end of it, so
// what is on the screen is what the file gets.
class PdfPen {
public:
    // One curve from `from` to `to`. A line of one point is a dot.
    struct Curve {
        PdfPoint from, bend, to;
    };
    // False if the point changes nothing.
    bool add(PdfPoint point);
    const std::vector<PdfPoint>& points() const { return points_; }
    static std::vector<Curve> curves(const std::vector<PdfPoint>& points);

private:
    std::vector<PdfPoint> points_;
};

// What somebody put on a page. Its places are those of Pdf: points from the left and the top of
// the page as it shows.
struct PdfAnnotation {
    enum class Kind : std::uint8_t {
        Highlight,
        Underline,
        Strikethrough,
        Note,
        TextBox,
        Drawing,
        Other, // for example a stamp
    };
    struct Reply {
        std::string author;
        std::string text;
        bool operator==(const Reply&) const = default;
    };
    std::uint32_t id = 0; // stays the same when the annotation changes
    int page = 0;
    Kind kind = Kind::Other;
    Pdf::Rect area;
    std::vector<Pdf::Rect> lines;               // of a mark
    std::vector<std::vector<PdfPoint>> strokes; // of a drawing
    std::string text;                           // the note, or the text of a text box
    std::string author;
    std::vector<Reply> replies;
    std::optional<PdfRgb> rgb;
    float size = 0; // of the text, or the width of the line
    // What Ord can change without losing a part of the look
    bool locked = false; // nothing at all
    bool can_move = false;
    bool can_recolor = false;
    bool can_write = false;
    bool can_resize = false; // the size

    bool is_mark() const { return kind <= Kind::Strikethrough; }
    std::optional<PdfColor> color() const; // if it is one of the five
};

// Why Ord does not annotate a PDF
enum class PdfLimit : std::uint8_t { TooLarge, Signed, Encrypted, Damaged };

// The annotations of a PDF, with undo. It never changes the bytes that it reads: a change adds
// objects behind them.
class PdfAnnotations {
public:
    static constexpr std::size_t most_bytes = std::size_t{256} * 1024 * 1024;
    static constexpr float note_side = 24;

    // With `only_to_read`, also a signed file opens. The caller must not write that.
    static std::expected<PdfAnnotations, PdfLimit> open(std::shared_ptr<const std::string> bytes,
                                                        bool only_to_read = false);
    // The same file without its signatures. Nothing if Ord cannot read it.
    static std::optional<std::string> unsigned_copy(std::shared_ptr<const std::string> bytes);

    const PdfFile& file() const { return file_; }
    // In the order of the pages. The last one of a page is on top.
    const std::vector<PdfAnnotation>& all() const { return all_; }
    const PdfAnnotation* find(std::uint32_t id) const;

    struct Mark {
        int page = 0;
        std::vector<Pdf::Rect> lines;
    };
    // A text as the app has laid it out: the operators of PDF that fill its shapes, from the left
    // and the top of the box
    struct TextLook {
        std::string text;
        float size = 12;
        std::string shapes;
    };
    // Each call is one step for undo(). The numbers are those of the new annotations.
    std::vector<std::uint32_t> mark(PdfAnnotation::Kind kind, PdfColor color,
                                    const std::vector<Mark>& marks);
    std::uint32_t add_note(int page, PdfPoint corner, PdfColor color);
    std::uint32_t add_text_box(int page, Pdf::Rect area, PdfColor color, const TextLook& look);
    std::uint32_t add_drawing(int page, const std::vector<PdfPoint>& points, float width,
                              PdfColor color);
    void remove(std::uint32_t id);
    void recolor(std::uint32_t id, PdfColor color);
    // As far as the page goes
    void move(std::uint32_t id, float dx, float dy);
    void set_width(std::uint32_t id, float width);
    void set_note(std::uint32_t id, const std::string& text);
    void set_text_box(std::uint32_t id, Pdf::Rect area, const TextLook& look);

    // Changes until end_step() are one step.
    void begin_step();
    // Nothing if the changes come to nothing.
    void end_step();
    // The pages that changed. Empty if there is nothing to do.
    std::vector<int> undo();
    std::vector<int> redo();
    bool can_undo() const { return done_ > 0 || !step_.empty(); }

    // Different for each state of the annotations. The same one again after undo().
    std::uint64_t state() const;
    bool is_changed() const { return state() != 0; } // from the file

    // Without the annotation `hidden`, if it is not 0
    PdfFile::Update update(std::uint32_t hidden = 0) const;
    // The complete new file
    std::string bytes() const;
    // True if `bytes` has the same pages and annotations as this.
    bool matches(const std::string& bytes) const;

private:
    using Object = std::shared_ptr<const PdfFile::Object>;
    struct Change { // null: as in the file, or no such object
        std::uint32_t number = 0;
        Object before, after;
    };
    struct ListChange {
        int page = 0;
        std::vector<std::uint32_t> before, after;
    };
    struct Step {
        std::vector<Change> objects;
        std::vector<ListChange> lists;
        std::uint64_t state = 0;
        bool empty() const { return objects.empty() && lists.empty(); }
    };

    explicit PdfAnnotations(PdfFile file) : file_(std::move(file)) {}
    void read_page(int page);
    PdfAnnotation read(int page, std::uint32_t number) const;
    const PdfValue& value(std::uint32_t number) const;
    std::optional<std::string> stream_of(const PdfValue& form) const;
    const PdfValue& at(const PdfValue& value) const;
    std::optional<std::uint32_t> look_of(const PdfValue& annotation) const;
    void put(std::uint32_t number, std::optional<PdfFile::Object> object);
    void put_list(int page, std::vector<std::uint32_t> list);
    std::uint32_t add(int page, PdfValue annotation, Pdf::Rect area, const std::string& look,
                      bool multiply);
    std::uint32_t put_look(std::uint32_t number, int page, Pdf::Rect area, const std::string& look,
                           bool multiply);
    std::string look_of_mark(const PdfAnnotation& mark, const PdfRgb& color, Pdf::Rect area) const;
    bool file_has(std::uint32_t number) const { return number < file_.next_number(); }
    void apply(const Step& step, bool forward);
    std::vector<int> pages_of(const Step& step) const;
    void refresh(const std::vector<int>& pages);
    Pdf::Rect shown(int page, const PdfValue& rect) const;
    void place(PdfValue& annotation, int page, Pdf::Rect area) const;
    struct Scope;

    PdfFile file_;
    std::uint32_t next_ = 1;
    std::map<std::uint32_t, Object> objects_; // the new and the changed ones
    std::map<std::uint32_t, PdfValue> inner_; // annotations that are no objects of their own
    std::vector<std::vector<std::uint32_t>> lists_, first_lists_; // of each page
    std::map<std::uint32_t, int> page_of_;
    std::vector<PdfAnnotation> all_;

    std::vector<Step> steps_;
    std::size_t done_ = 0;
    Step step_;
    int depth_ = 0;
    std::uint64_t last_state_ = 0;
};

} // namespace ord
