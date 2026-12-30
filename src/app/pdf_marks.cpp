// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "pdf_marks.h"

#include "count_use.h"
#include "pdf_text_look.h"

#include "core/file.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace ord {

using namespace Qt::StringLiterals;

namespace {

using Kind = PdfAnnotation::Kind;

constexpr float narrowest_box = 24;

QColor to_color(const PdfRgb& rgb) {
    return {rgb[0], rgb[1], rgb[2]};
}

bool is_blank(const std::string& text) {
    return text.find_first_not_of(" \t\r\n") == std::string::npos;
}

PdfPoint size_of(const PdfFile::Page& page) {
    const auto wide = static_cast<float>(page.right - page.left);
    const auto high = static_cast<float>(page.top - page.bottom);
    return page.turned % 180 == 0 ? PdfPoint{.x = wide, .y = high} : PdfPoint{.x = high, .y = wide};
}

bool is_right(const PdfAnnotations& file, const std::string& bytes) {
    if (!file.matches(bytes)) {
        return false;
    }
    const auto pdf = Pdf::open(std::make_shared<const std::string>(bytes), PdfFile::Update());
    return pdf && (*pdf)->pages().size() == file.file().pages().size();
}

} // namespace

// ---------------------------------------------------------------- reading

PdfMarks::Read PdfMarks::readFile(const std::filesystem::path& file, const std::string& password,
                                  std::shared_ptr<const std::string> bytes, bool all) {
    Read result;
    result.stamp = stamp_of(file);
    if (bytes == nullptr) {
        if (result.stamp.size > PdfAnnotations::most_bytes) {
            result.limit = PdfLimit::TooLarge;
            return result;
        }
        auto loaded = load_bytes(file);
        if (!loaded) {
            result.limit = PdfLimit::Damaged;
            return result;
        }
        bytes = std::make_shared<const std::string>(loaded->substr(0, loaded->size()));
    }
    auto opened = PdfAnnotations::open(bytes);
    if (!opened) {
        result.limit = opened.error();
        if (result.limit == PdfLimit::Signed) {
            opened = PdfAnnotations::open(bytes, true);
        } else if (result.limit != PdfLimit::TooLarge) {
            // PDFium reads more files than Ord. What it writes, Ord can read.
            if (const auto pdf = Pdf::open(file, password)) {
                auto open = std::make_shared<const std::string>((*pdf)->rewritten());
                opened = PdfAnnotations::open(std::move(open), true);
                if (opened && result.limit == PdfLimit::Damaged) {
                    result.limit.reset();
                }
            }
        }
    }
    if (opened) {
        if (result.limit || (!all && opened->file().bytes().size() > small_file)) {
            result.light = opened->all();
        } else {
            result.file = std::move(*opened);
        }
    }
    return result;
}

PdfMarks::PdfMarks(QObject* parent) : QObject(parent) {
    connect(this, &PdfMarks::changed, this, [this] {
        if (std::exchange(last_typing_, typing_) != typing_) {
            Q_EMIT typingChanged();
        }
    });
}

void PdfMarks::forget() {
    background_.stop();
    file_.reset();
    light_.clear();
    limit_.reset();
    waiting_.clear();
    recovered_.reset();
    reading_ = false;
    selected_ = card_ = typing_ = 0;
    writes_ = drags_ = false;
    page_edits_.clear();
    saved_state_ = saving_state_ = state_before_ = 0;
    tool_ = NoTool;
}

void PdfMarks::read(const std::filesystem::path& file, const std::string& password,
                    std::shared_ptr<const std::string> recovered) {
    forget();
    path_ = file;
    password_ = password;
    recovered_ = std::move(recovered);
    reading_ = true;
    background_.run(
        this,
        [file, password, bytes = recovered_](const std::stop_token& /*stop*/) {
            return readFile(file, password, bytes, bytes != nullptr);
        },
        [this](Read result) {
            reading_ = false;
            file_ = std::move(result.file);
            light_ = std::move(result.light);
            limit_ = result.limit;
            stamp_ = result.stamp;
            const auto waiting = std::exchange(waiting_, {});
            for (const auto& each : waiting) {
                change(each);
            }
            Q_EMIT changed();
        });
    Q_EMIT changed();
}

void PdfMarks::change(std::function<std::vector<int>(PdfAnnotations& file)> what) {
    if (limit_) {
        return;
    }
    if (file_) {
        apply(what);
        return;
    }
    waiting_.push_back(std::move(what));
    if (std::exchange(reading_, true)) {
        return;
    }
    background_.run(
        this,
        [file = path_, password = password_](const std::stop_token& /*stop*/) {
            return readFile(file, password, nullptr, true);
        },
        [this](Read result) {
            reading_ = false;
            const auto waiting = std::exchange(waiting_, {});
            // Another program can have changed it. The viewer sees that soon.
            if (result.file && result.stamp == stamp_) {
                file_ = std::move(result.file);
                light_.clear();
                for (const auto& each : waiting) {
                    apply(each);
                }
            }
        });
}

void PdfMarks::apply(const std::function<std::vector<int>(PdfAnnotations& file)>& what) {
    if (!file_) {
        return;
    }
    const std::vector<int> pages = what(*file_);
    if (!pages.empty()) {
        ++edit_;
        for (const int page : pages) {
            page_edits_[page] = edit_;
        }
        Q_EMIT edited();
    }
    Q_EMIT changed();
}

// ---------------------------------------------------------------- tools

void PdfMarks::setOpen(bool open) {
    if (std::exchange(open_, open) != open) {
        if (!open) {
            endWriting();
            tool_ = NoTool;
        } else if (!file_ && !limit_) {
            change([](PdfAnnotations&) { return std::vector<int>(); }); // loads it
        }
        Q_EMIT changed();
    }
}

void PdfMarks::setTool(Tool tool) {
    if (std::exchange(tool_, tool) != tool) {
        Q_EMIT changed();
    }
}

void PdfMarks::choose(Tool tool) {
    if (limit_) {
        setOpen(true); // it says why
        return;
    }
    endWriting();
    if (tool != NoTool && tool <= Strikethrough && text_selected_) {
        Q_EMIT markWanted(tool == Highlight   ? Kind::Highlight
                          : tool == Underline ? Kind::Underline
                                              : Kind::Strikethrough);
        return;
    }
    if (const PdfAnnotation* now = selected(); tool == Note && now != nullptr && now->is_mark()) {
        openCard(now->id);
        return;
    }
    const bool on = tool != tool_;
    if (on) {
        select(0);
        setOpen(true);
    }
    setTool(on ? tool : NoTool);
    Q_EMIT focusWanted();
}

bool PdfMarks::run(CommandId command) {
    switch (command) {
    case CommandId::AnnotationBar:
        setOpen(!open_);
        return true;
    case CommandId::Highlight:
        choose(Highlight);
        return true;
    case CommandId::Underline:
        choose(Underline);
        return true;
    case CommandId::Strikethrough:
        choose(Strikethrough);
        return true;
    case CommandId::AddNote:
        choose(Note);
        return true;
    case CommandId::AddTextBox:
        choose(TextBox);
        return true;
    case CommandId::Pen:
        choose(Pen);
        return true;
    case CommandId::NextChange:
        selectNext(1);
        return true;
    case CommandId::PreviousChange:
        selectNext(-1);
        return true;
    case CommandId::Undo:
        undo();
        return true;
    case CommandId::Redo:
        redo();
        return true;
    default:
        return false;
    }
}

bool PdfMarks::leave() {
    if (isCardOpen() || isTyping()) {
        endWriting();
        Q_EMIT focusWanted();
        return true;
    }
    if (hasSelected()) {
        select(0);
        return true;
    }
    if (open_ || tool_ != NoTool) {
        setTool(NoTool);
        setOpen(false);
        Q_EMIT focusWanted();
        return true;
    }
    return false;
}

int PdfMarks::count() const {
    return static_cast<int>(all().size());
}

QString PdfMarks::reason() const {
    if (!limit_) {
        return {};
    }
    switch (*limit_) {
    case PdfLimit::TooLarge:
        return tr("This PDF is larger than 256 MB. Ord does not annotate it.");
    case PdfLimit::Signed:
        return tr("This PDF is signed. A change makes the signature invalid.");
    case PdfLimit::Encrypted:
        return tr("This PDF is encrypted. Ord does not annotate it, because a save could remove "
                  "the encryption.");
    case PdfLimit::Damaged:
        break;
    }
    return tr("This PDF is damaged. Ord shows it, but does not annotate it.");
}

namespace {

Kind kind_of(PdfMarks::Tool tool) {
    switch (tool) {
    case PdfMarks::Underline:
        return Kind::Underline;
    case PdfMarks::Strikethrough:
        return Kind::Strikethrough;
    case PdfMarks::Note:
        return Kind::Note;
    case PdfMarks::TextBox:
        return Kind::TextBox;
    case PdfMarks::Pen:
        return Kind::Drawing;
    case PdfMarks::Highlight:
    case PdfMarks::NoTool:
        break;
    }
    return Kind::Highlight;
}

} // namespace

int PdfMarks::color() const {
    if (const PdfAnnotation* const now = selected()) {
        return now->color() ? static_cast<int>(*now->color()) : -1;
    }
    return color_;
}

void PdfMarks::setColor(int color) {
    if (color < 0 || color >= pdf_colors) {
        return;
    }
    color_ = color;
    Q_EMIT lastChanged(color_, double{size_}, double{width_});
    if (const PdfAnnotation* const now = selected(); now != nullptr && now->can_recolor) {
        change([id = now->id, page = now->page, color](PdfAnnotations& file) {
            file.recolor(id, static_cast<PdfColor>(color));
            return std::vector{page};
        });
    }
    Q_EMIT changed();
}

QVariantList PdfMarks::colors() const {
    const PdfAnnotation* const now = selected();
    const Kind kind = now != nullptr ? now->kind : kind_of(tool_);
    QVariantList all;
    for (int i = 0; i < pdf_colors; ++i) {
        const auto color = static_cast<PdfColor>(i);
        all.append(to_color(kind == Kind::Highlight || kind == Kind::Note ? pdf_fill(color)
                            : kind == Kind::TextBox                       ? pdf_text(color)
                                                                          : pdf_ink(color)));
    }
    return all;
}

bool PdfMarks::canColor() const {
    const PdfAnnotation* const now = selected();
    return !limit_ && (now == nullptr || now->can_recolor);
}

double PdfMarks::textSize() const {
    const PdfAnnotation* const now = selected();
    return double{now != nullptr && now->kind == Kind::TextBox ? now->size : size_};
}

void PdfMarks::setTextSize(double size) {
    size_ = static_cast<float>(std::clamp(size, 4.0, 144.0));
    Q_EMIT lastChanged(color_, double{size_}, double{width_});
    const PdfAnnotation* const now = selected();
    if (now != nullptr && now->kind == Kind::TextBox && now->can_write && now->size != size_) {
        showBox(now->id, QString::fromStdString(now->text), size_, now->area.left, now->area.right);
    }
    Q_EMIT changed();
}

void PdfMarks::stepTextSize(int by) {
    const auto now = static_cast<float>(textSize());
    if (by > 0) {
        const auto* const next = std::ranges::upper_bound(text_sizes, now + 0.01F);
        if (next != text_sizes.end()) {
            setTextSize(double{*next});
        }
    } else {
        const auto* const at = std::ranges::lower_bound(text_sizes, now - 0.01F);
        if (at != text_sizes.begin()) {
            setTextSize(double{*std::prev(at)});
        }
    }
}

bool PdfMarks::hasSizes() const {
    const PdfAnnotation* const now = selected();
    return now != nullptr ? now->kind == Kind::TextBox && now->can_write : tool_ == TextBox;
}

double PdfMarks::penWidth() const {
    const PdfAnnotation* const now = selected();
    return double{now != nullptr && now->kind == Kind::Drawing ? now->size : width_};
}

void PdfMarks::setPenWidth(double width) {
    width_ = static_cast<float>(std::clamp(width, 0.5, 24.0));
    Q_EMIT lastChanged(color_, double{size_}, double{width_});
    const PdfAnnotation* const now = selected();
    if (now != nullptr && now->kind == Kind::Drawing && now->can_resize) {
        change([id = now->id, page = now->page, wide = width_](PdfAnnotations& file) {
            file.set_width(id, wide);
            return std::vector{page};
        });
    }
    Q_EMIT changed();
}

bool PdfMarks::hasWidths() const {
    const PdfAnnotation* const now = selected();
    return now != nullptr ? now->kind == Kind::Drawing && now->can_resize : tool_ == Pen;
}

void PdfMarks::useLast(int color, double size, double width) {
    color_ = std::clamp(color, 0, pdf_colors - 1);
    size_ = static_cast<float>(std::clamp(size, 4.0, 144.0));
    width_ = static_cast<float>(std::clamp(width, 0.5, 24.0));
    Q_EMIT changed();
}

// ---------------------------------------------------------------- annotations

const PdfAnnotation* PdfMarks::find(std::uint32_t id) const {
    if (id == 0) {
        return nullptr;
    }
    const auto found = std::ranges::find(all(), id, &PdfAnnotation::id);
    return found != all().end() ? &*found : nullptr;
}

bool PdfMarks::canDelete() const {
    const PdfAnnotation* const now = selected();
    return !limit_ && now != nullptr && !now->locked;
}

QString PdfMarks::nameOf(const PdfAnnotation& annotation) {
    const QString kind = annotation.kind == Kind::Highlight       ? tr("highlight")
                         : annotation.kind == Kind::Underline     ? tr("underline")
                         : annotation.kind == Kind::Strikethrough ? tr("strikethrough")
                         : annotation.kind == Kind::Note          ? tr("note")
                         : annotation.kind == Kind::TextBox       ? tr("text box")
                         : annotation.kind == Kind::Drawing       ? tr("drawing")
                                                                  : tr("annotation");
    const std::array names{tr("Yellow"), tr("Green"), tr("Blue"), tr("Pink"), tr("Purple")};
    const auto color = annotation.color();
    QString name = color ? tr("%1 %2", "a color and a kind")
                               .arg(names.at(static_cast<std::size_t>(*color)), kind)
                         : kind;
    name += u", "_s + tr("page %1").arg(annotation.page + 1);
    return annotation.text.empty() ? name
                                   : name + u": "_s + QString::fromStdString(annotation.text);
}

QString PdfMarks::selectedName() const {
    const PdfAnnotation* const now = selected();
    return now != nullptr ? nameOf(*now) : QString();
}

void PdfMarks::select(std::uint32_t id) {
    if (id == selected_) {
        return;
    }
    endWriting();
    selected_ = id;
    if (id != 0 && !file_ && !limit_) {
        change([](PdfAnnotations&) { return std::vector<int>(); }); // soon the user changes it
    }
    Q_EMIT changed();
}

void PdfMarks::selectNext(int by) {
    const int count = this->count();
    if (count == 0) {
        return;
    }
    const auto now = std::ranges::find(all(), selected_, &PdfAnnotation::id);
    const int at =
        now == all().end() ? (by > 0 ? -1 : count) : static_cast<int>(now - all().begin());
    select(all()[static_cast<std::size_t>((at + by + count) % count)].id);
    Q_EMIT placeWanted();
}

void PdfMarks::remove() {
    if (!canDelete()) {
        return;
    }
    endWriting();
    if (const PdfAnnotation* const now = selected()) {
        change([id = now->id, page = now->page](PdfAnnotations& file) {
            file.remove(id);
            return std::vector{page};
        });
        select(0);
    }
}

void PdfMarks::countTool(const char* tool) const {
    if (file_ && !limit_) {
        count_use("pdf_annotate", {{"tool", tool}});
    }
}

void PdfMarks::mark(Kind kind, const std::vector<PdfAnnotations::Mark>& marks) {
    countTool(kind == Kind::Highlight   ? "highlight"
              : kind == Kind::Underline ? "underline"
                                        : "strikethrough");
    change([kind, marks, color = static_cast<PdfColor>(color_)](PdfAnnotations& file) {
        std::vector<int> pages;
        pages.reserve(marks.size());
        for (const PdfAnnotations::Mark& each : marks) {
            pages.push_back(each.page);
        }
        file.mark(kind, color, marks);
        return pages;
    });
}

void PdfMarks::addNote(int page, PdfPoint center) {
    countTool("note");
    endWriting();
    setTool(NoTool);
    change([this, page, center, color = static_cast<PdfColor>(color_)](PdfAnnotations& file) {
        state_before_ = file.state();
        file.begin_step();
        writes_ = true;
        text_before_.reset();
        constexpr float half = PdfAnnotations::note_side / 2;
        card_ = selected_ =
            file.add_note(page, {.x = center.x - half, .y = center.y - half}, color);
        return std::vector{page};
    });
}

void PdfMarks::addTextBox(int page, PdfPoint corner, float width) {
    countTool("text");
    endWriting();
    setTool(NoTool);
    change([this, page, corner, width, size = size_,
            color = static_cast<PdfColor>(color_)](PdfAnnotations& file) {
        state_before_ = file.state();
        file.begin_step();
        writes_ = true;
        text_before_.reset();
        const PdfPoint most = size_of(file.file().pages()[static_cast<std::size_t>(page)]);
        const float wide = std::min(std::max(width, narrowest_box), most.x);
        const float left = std::clamp(corner.x, 0.0F, most.x - wide);
        const BoxLook look = lay_out_box({}, size, wide);
        const float top = std::clamp(corner.y, 0.0F, std::max(0.0F, most.y - look.height));
        typing_ = selected_ = file.add_text_box(
            page, {.left = left, .top = top, .right = left + wide, .bottom = top + look.height},
            color, look.look);
        return std::vector{page};
    });
}

void PdfMarks::showBox(std::uint32_t id, const QString& text, float size, float left, float right) {
    change([id, text, size, left, right](PdfAnnotations& file) {
        const PdfAnnotation* const now = file.find(id);
        if (now == nullptr) {
            return std::vector<int>();
        }
        const int page = now->page;
        const PdfPoint most = size_of(file.file().pages()[static_cast<std::size_t>(page)]);
        const BoxLook look = lay_out_box(text, size, right - left);
        // A long text moves up at the end of the page.
        const float top =
            std::max(std::min(now->area.top, most.y - look.height), std::min(0.0F, now->area.top));
        file.set_text_box(
            id, {.left = left, .top = top, .right = right, .bottom = top + look.height}, look.look);
        return std::vector{page};
    });
}

void PdfMarks::draw(int page, const std::vector<PdfPoint>& points) {
    countTool("pen");
    change([page, points, width = width_,
            color = static_cast<PdfColor>(color_)](PdfAnnotations& file) {
        file.add_drawing(page, points, width, color);
        return std::vector{page};
    });
}

void PdfMarks::beginDrag() {
    if (file_ && !limit_ && !std::exchange(drags_, true)) {
        file_->begin_step();
    }
}

void PdfMarks::dragTo(PdfPoint corner) {
    const PdfAnnotation* const now = selected();
    if (!drags_ || now == nullptr) {
        return;
    }
    const float dx = corner.x - now->area.left;
    const float dy = corner.y - now->area.top;
    if (std::abs(dx) < 0.01F && std::abs(dy) < 0.01F) {
        return;
    }
    nudge(dx, dy);
}

void PdfMarks::widen(float left, float right) {
    const PdfAnnotation* const now = selected();
    if (!drags_ || now == nullptr || now->kind != Kind::TextBox || !file_) {
        return;
    }
    const float most = size_of(file_->file().pages()[static_cast<std::size_t>(now->page)]).x;
    if (left != now->area.left) {
        left = std::clamp(left, 0.0F, std::max(0.0F, right - narrowest_box));
    } else {
        right = std::max(std::min(right, most), left + narrowest_box);
    }
    showBox(now->id, QString::fromStdString(now->text), now->size, left, right);
}

void PdfMarks::endDrag() {
    if (std::exchange(drags_, false) && file_) {
        file_->end_step();
        Q_EMIT changed();
    }
}

void PdfMarks::nudge(float dx, float dy) {
    if (const PdfAnnotation* const now = selected(); now != nullptr && now->can_move) {
        change([id = now->id, page = now->page, dx, dy](PdfAnnotations& file) {
            file.move(id, dx, dy);
            return std::vector{page};
        });
    }
}

// ---------------------------------------------------------------- writing

void PdfMarks::openCard(std::uint32_t id) {
    const PdfAnnotation* const now = find(id);
    if (now == nullptr || card_ == id) {
        return;
    }
    select(id);
    endWriting();
    card_ = id;
    if (now->can_write) {
        change([this, id](PdfAnnotations& file) {
            if (card_ == id && !std::exchange(writes_, true)) {
                state_before_ = file.state();
                text_before_ = file.find(id)->text;
                file.begin_step();
            }
            return std::vector<int>();
        });
    }
    Q_EMIT changed();
}

QString PdfMarks::cardAuthor() const {
    const PdfAnnotation* const now = find(card_);
    return now != nullptr ? QString::fromStdString(now->author) : QString();
}

QString PdfMarks::cardText() const {
    const PdfAnnotation* const now = find(card_);
    return now != nullptr ? QString::fromStdString(now->text) : QString();
}

QVariantList PdfMarks::cardReplies() const {
    QVariantList all;
    if (const PdfAnnotation* const now = find(card_)) {
        for (const PdfAnnotation::Reply& each : now->replies) {
            all.append(QVariantMap{{u"author"_s, QString::fromStdString(each.author)},
                                   {u"text"_s, QString::fromStdString(each.text)}});
        }
    }
    return all;
}

QString PdfMarks::cardReason() const {
    const PdfAnnotation* const now = find(card_);
    if (now == nullptr || (!limit_ && now->can_write)) {
        return {};
    }
    return limit_        ? reason()
           : now->locked ? tr("This note is locked.")
                         : tr("This text has a format that Ord cannot keep, so it cannot change.");
}

void PdfMarks::writeCard(const QString& text) {
    const PdfAnnotation* const now = find(card_);
    if (now == nullptr || !now->can_write) {
        return;
    }
    change([id = card_, page = now->page, text = text.toStdString()](PdfAnnotations& file) {
        const bool had_sign = !file.find(id)->text.empty();
        file.set_note(id, text);
        // The sheet looks the same with any text.
        return had_sign == !text.empty() ? std::vector<int>() : std::vector{page};
    });
}

void PdfMarks::closeCard() {
    endWriting();
}

void PdfMarks::typeIn(std::uint32_t id) {
    const PdfAnnotation* const now = find(id);
    if (now == nullptr || now->kind != Kind::TextBox || !now->can_write || typing_ == id) {
        return;
    }
    select(id);
    endWriting();
    change([this, id](PdfAnnotations& file) {
        const PdfAnnotation* const box = file.find(id);
        if (box == nullptr) {
            return std::vector<int>();
        }
        state_before_ = file.state();
        text_before_ = box->text;
        file.begin_step();
        writes_ = true;
        typing_ = id;
        return std::vector{box->page};
    });
}

QString PdfMarks::typedText() const {
    const PdfAnnotation* const now = find(typing_);
    return now != nullptr ? QString::fromStdString(now->text) : QString();
}

void PdfMarks::type(const QString& text) {
    const PdfAnnotation* const now = find(typing_);
    if (now != nullptr && now->text != text.toStdString()) {
        showBox(typing_, text, now->size, now->area.left, now->area.right);
    }
}

void PdfMarks::endTyping() {
    endWriting();
}

QColor PdfMarks::typingColor() const {
    const PdfAnnotation* const now = find(typing_);
    return now != nullptr && now->rgb ? to_color(*now->rgb) : QColor(Qt::black);
}

QFont PdfMarks::typingFont() const {
    const PdfAnnotation* const now = find(typing_);
    return box_font(now != nullptr ? now->size : size_);
}

void PdfMarks::endWriting() {
    if (const PdfAnnotation* const box = find(typing_)) {
        Q_EMIT typingEnds(box->page, box->area);
    }
    const std::uint32_t id = std::exchange(card_, 0) | std::exchange(typing_, 0);
    if (id == 0) {
        return;
    }
    if (std::exchange(writes_, false)) {
        apply([&](PdfAnnotations& file) {
            const PdfAnnotation* const now = file.find(id);
            std::vector<int> pages;
            if (now != nullptr) {
                pages.push_back(now->page);
                // One without a text disappears, but not if it came like that with the file.
                if (is_blank(now->text) && !now->is_mark() && text_before_ != std::string()) {
                    file.remove(id);
                    selected_ = 0;
                }
            }
            file.end_step();
            return pages;
        });
    }
    Q_EMIT changed();
}

bool PdfMarks::isEmptyDraft() const {
    const PdfAnnotation* const now = find(card_ != 0 ? card_ : typing_);
    return writes_ && !text_before_ && now != nullptr && is_blank(now->text);
}

void PdfMarks::cutStep() {
    if (writes_ && file_ && !isEmptyDraft()) {
        file_->end_step();
        state_before_ = file_->state();
        file_->begin_step();
        const PdfAnnotation* const now = find(card_ != 0 ? card_ : typing_);
        text_before_ = now != nullptr ? now->text : std::string();
    }
}

void PdfMarks::undo() {
    endWriting();
    change([](PdfAnnotations& file) { return file.undo(); });
}

void PdfMarks::redo() {
    endWriting();
    change([](PdfAnnotations& file) { return file.redo(); });
}

// ---------------------------------------------------------------- file

bool PdfMarks::isModified() const {
    if (recovered_ != nullptr) {
        return true;
    }
    return file_ && (isEmptyDraft() ? state_before_ : file_->state()) != saved_state_;
}

Viewer::Saver PdfMarks::saver() {
    if (!file_) { // a copy of the file as it is
        return
            [from = path_](
                const std::filesystem::path& to,
                const std::optional<FileStamp>& expected) -> std::expected<FileStamp, SaveError> {
                const auto bytes = load_bytes(from);
                if (!bytes) {
                    return std::unexpected(
                        SaveError{.kind = SaveError::Kind::System, .code = bytes.error()});
                }
                return save_content(
                    to,
                    [&](const PutBytes& put) -> std::expected<void, SaveError> {
                        put(bytes->substr(0, bytes->size()));
                        return {};
                    },
                    expected);
            };
    }
    cutStep();
    const bool draft = isEmptyDraft();
    if (!file_) {
        return {};
    }
    saving_state_ = draft ? state_before_ : file_->state();
    PdfAnnotations copy = *file_;
    if (draft) {
        copy.remove(card_ != 0 ? card_ : typing_);
    }
    return [copy = std::move(copy)](
               const std::filesystem::path& to,
               const std::optional<FileStamp>& expected) -> std::expected<FileStamp, SaveError> {
        const std::string bytes = copy.bytes();
        if (copy.is_changed() && !is_right(copy, bytes)) {
            return std::unexpected(SaveError{.kind = SaveError::Kind::NotRight});
        }
        return save_content(
            to,
            [&](const PutBytes& put) -> std::expected<void, SaveError> {
                put(bytes);
                return {};
            },
            expected);
    };
}

void PdfMarks::saved(const std::filesystem::path& file, const FileStamp& stamp) {
    path_ = file;
    stamp_ = stamp;
    saved_state_ = saving_state_;
    recovered_.reset();
    Q_EMIT changed();
}

std::function<std::string()> PdfMarks::keeper() const {
    if (!file_ || file_->file().bytes().size() > most_to_recover) {
        return {};
    }
    const std::uint32_t draft = isEmptyDraft() ? (card_ != 0 ? card_ : typing_) : 0;
    return [bytes = file_->file().shared(), change = file_->update(draft)] {
        return PdfFile::with(*bytes, change);
    };
}

std::optional<PdfMarks::Shown> PdfMarks::shown() const {
    if (!file_) {
        return std::nullopt;
    }
    return Shown{.bytes = file_->file().shared(),
                 .change = file_->update(typing_),
                 .edit = edit_,
                 .pages = page_edits_};
}

} // namespace ord
