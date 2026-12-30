// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "editor_view.h"

#include "core/markdown_edit.h"
#include "core/utf8.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QStyleHints>
#include <QTextBoundaryFinder>

#include <algorithm>
#include <array>
#include <cmath>

namespace ord {
namespace {

constexpr double lines_per_wheel_step = 3;
constexpr double row_end_x = 1e7; // right of all text, and in the range of QFixed
// What a text sent to the input method, or offered as primary selection, has at most.
constexpr std::size_t most_offered_text = 1'000'000;

QString to_qstring(std::string_view bytes) {
    return QString::fromStdU16String(utf8::to_utf16(bytes));
}

bool is_printable(const QString& text) {
    return !text.isEmpty() && (text.at(0).isPrint() || text.at(0).isSurrogate());
}

} // namespace

// ---------------------------------------------------------------- motion

template <typename Target>
void EditorView::moveCarets(bool select, Target target) {
    const QPointF before = caretPoint();
    std::vector<Place> places;
    places.reserve(carets_.size());
    for (const Caret& caret : carets_) {
        places.push_back(target(caret));
    }
    for (std::size_t i = 0; i < carets_.size(); ++i) {
        Caret& caret = carets_[i];
        caret.caret = places[i].offset;
        caret.row_end = places[i].row_end;
        caret.wanted_x = -1;
        if (!select) {
            caret.anchor = caret.caret;
        }
    }
    normalizeCarets();
    document_->sealUndoStep();
    caretsMoved(before);
}

void EditorView::moveVertically(std::ptrdiff_t rows, bool select) {
    std::vector<double> wanted;
    wanted.reserve(carets_.size());
    for (const Caret& caret : carets_) {
        wanted.push_back(caret.wanted_x >= 0 ? caret.wanted_x : xOf(caret));
    }
    std::size_t index = 0;
    const std::size_t count = carets_.size();
    moveCarets(select, [&](const Caret& caret) {
        const double x = wanted[index++];
        const auto row = rowFrom(rowOf(caret), rows);
        return row ? placeInRow(*row, x) : Place{.offset = rows < 0 ? 0 : text().size()};
    });
    if (carets_.size() == count) {
        for (std::size_t i = 0; i < count; ++i) {
            carets_[i].wanted_x = wanted[i];
        }
    }
}

bool EditorView::handleMotion(QKeyEvent* event) {
    struct Motion {
        QKeySequence::StandardKey move;
        QKeySequence::StandardKey select;
        Place (*target)(const EditorView&, const Caret&);
    };
    // The first Home goes to the start of the row, or to the first text of the line.
    static constexpr auto row_start = [](const EditorView& view, const Caret& caret) {
        const RowId row = view.rowOf(caret);
        const QTextLayout& layout = *view.layouts_.at(row.block).layout;
        int column = layout.lineAt(row.row).textStart();
        if (column == 0 && row.block.part == 0) {
            const QString& line = layout.text();
            while (column < line.size() && line.at(column).isSpace()) {
                ++column;
            }
            if (view.layouts_.offsetOf(row.block, column) == caret.caret) {
                column = 0;
            }
        }
        return Place{.offset = view.layouts_.offsetOf(row.block, column)};
    };
    static constexpr auto row_end = [](const EditorView& view, const Caret& caret) {
        return view.placeInRow(view.rowOf(caret), row_end_x);
    };
    static constexpr std::array motions{
        Motion{QKeySequence::MoveToNextWord, QKeySequence::SelectNextWord,
               [](const EditorView& v, const Caret& c) {
                   return Place{.offset = v.step(c.caret, true, Unit::Word)};
               }},
        Motion{QKeySequence::MoveToPreviousWord, QKeySequence::SelectPreviousWord,
               [](const EditorView& v, const Caret& c) {
                   return Place{.offset = v.step(c.caret, false, Unit::Word)};
               }},
        Motion{QKeySequence::MoveToStartOfLine, QKeySequence::SelectStartOfLine,
               [](const EditorView& v, const Caret& c) { return row_start(v, c); }},
        Motion{QKeySequence::MoveToEndOfLine, QKeySequence::SelectEndOfLine,
               [](const EditorView& v, const Caret& c) { return row_end(v, c); }},
        Motion{QKeySequence::MoveToStartOfDocument, QKeySequence::SelectStartOfDocument,
               [](const EditorView&, const Caret&) { return Place{}; }},
        Motion{QKeySequence::MoveToEndOfDocument, QKeySequence::SelectEndOfDocument,
               [](const EditorView& v, const Caret&) { return Place{.offset = v.text().size()}; }},
    };
    for (const Motion& motion : motions) {
        const bool select = event->matches(motion.select);
        if (select || event->matches(motion.move)) {
            moveCarets(select, [&](const Caret& caret) { return motion.target(*this, caret); });
            return true;
        }
    }

    const bool select = event->modifiers().testFlag(Qt::ShiftModifier);
    if ((event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) != 0) {
        return false;
    }
    const auto sideways = [&](bool forward) {
        // Without Shift, a selection collapses to its edge.
        moveCarets(select, [&](const Caret& caret) {
            if (!select && !caret.empty()) {
                return Place{.offset = forward ? caret.end() : caret.begin()};
            }
            return Place{.offset = step(caret.caret, forward, Unit::Character)};
        });
    };
    const auto page = std::max<std::ptrdiff_t>(
        1, static_cast<std::ptrdiff_t>((height() - bottom_inset_) / lineHeight()) - 1);
    switch (event->key()) {
    case Qt::Key_Left:
        sideways(false);
        return true;
    case Qt::Key_Right:
        sideways(true);
        return true;
    case Qt::Key_Up:
        moveVertically(-1, select);
        return true;
    case Qt::Key_Down:
        moveVertically(1, select);
        return true;
    case Qt::Key_PageUp:
        moveVertically(-page, select);
        return true;
    case Qt::Key_PageDown:
        moveVertically(page, select);
        return true;
    default:
        return false;
    }
}

// ---------------------------------------------------------------- edit

void EditorView::replaceSelections(std::string_view with) {
    Q_EMIT textInput();
    const QPointF point = caretPoint();
    const Selections before = selections();
    const std::size_t primary = primary_;
    std::vector<Edit> edits;
    edits.reserve(carets_.size());
    for (const Caret& caret : carets_) {
        edits.push_back(
            {.offset = caret.begin(), .removed = caret.end() - caret.begin(), .inserted = with});
    }
    document_->edit(edits, before);

    std::size_t end = 0;     // of the replaced part, in the old text
    std::size_t new_end = 0; // and in the new one
    std::vector<Caret> after;
    for (const Edit& edit : edits) {
        new_end += edit.offset - end + with.size();
        end = edit.offset + edit.removed;
        after.push_back(Caret{{.anchor = new_end, .caret = new_end}});
    }
    carets_ = std::move(after);
    primary_ = primary;
    normalizeCarets();
    caretsMoved(point);
}

void EditorView::apply(const EditPlan& plan, bool command) {
    const QPointF point = caretPoint();
    const std::vector<Edit> edits = plan.edits();
    if (edits.empty()) {
        return;
    }
    Q_EMIT textInput();
    if (command) {
        document_->sealUndoStep();
    }
    const std::size_t primary = primary_;
    document_->edit(edits, selections());
    carets_.clear();
    for (const Selection& selection : plan.after) {
        carets_.push_back(Caret{selection});
    }
    primary_ = std::min(primary, carets_.size() - 1);
    normalizeCarets();
    document_->setSelectionsAfter(selections());
    if (command) {
        document_->sealUndoStep();
    }
    caretsMoved(point);
}

// Of the selections, or of the words at the carets.
void EditorView::changeCase(CommandId command) {
    for (Caret& caret : carets_) {
        if (caret.empty()) {
            const TextRange word = unitAt(caret.caret, Unit::Word);
            caret = Caret{{.anchor = word.begin, .caret = word.end}};
        }
    }
    normalizeCarets();
    EditPlan plan;
    std::size_t added = 0; // wraps around if the text gets shorter, and back
    for (const Caret& caret : carets_) {
        const std::size_t size = caret.end() - caret.begin();
        const std::string old = text().substr(caret.begin(), size);
        QString changed = to_qstring(old);
        if (command == CommandId::UpperCase) {
            changed = changed.toUpper();
        } else {
            changed = changed.toLower();
        }
        if (command == CommandId::Capitalize) {
            QTextBoundaryFinder words(QTextBoundaryFinder::Word, changed);
            QString result = changed;
            while (words.position() >= 0 && words.position() < changed.size()) {
                if (words.boundaryReasons().testFlag(QTextBoundaryFinder::StartOfItem)) {
                    result[words.position()] = changed.at(words.position()).toTitleCase();
                }
                words.toNextBoundary();
            }
            changed = result;
        }
        std::string replacement = changed.toStdString();
        const std::size_t begin = caret.begin() + added;
        const std::size_t end = begin + replacement.size();
        const bool forward = caret.caret >= caret.anchor;
        plan.after.push_back({.anchor = forward ? begin : end, .caret = forward ? end : begin});
        added += replacement.size() - size;
        if (replacement != old) {
            plan.add(caret.begin(), size, std::move(replacement));
        }
    }
    apply(plan, true);
}

// Adds a caret in the same column of the next line, or takes back one that went the other way.
void EditorView::addCaret(bool below) {
    const QPointF before = caretPoint();
    if (carets_.size() == 1) {
        added_carets_ = 0;
    }
    if (below ? added_carets_ < 0 : added_carets_ > 0) {
        carets_.erase(below ? carets_.begin() : carets_.end() - 1);
        primary_ = below ? 0 : carets_.size() - 1;
    } else {
        Caret& from = below ? carets_.back() : carets_.front();
        const std::size_t line = text().line_of(from.caret);
        if (below ? line + 1 == text().line_count() : line == 0) {
            return;
        }
        if (from.wanted_x < 0) {
            from.wanted_x = xOf(from);
        }
        const std::size_t start = text().line_start(below ? line + 1 : line - 1);
        const RowId row{.block = layouts_.blockOf(start), .row = 0};
        const Place place = placeInRow(row, from.wanted_x);
        Caret added{{.anchor = place.offset, .caret = place.offset}};
        added.wanted_x = from.wanted_x;
        added.row_end = place.row_end;
        carets_.insert(below ? carets_.end() : carets_.begin(), added);
        primary_ = below ? carets_.size() - 1 : 0;
    }
    added_carets_ += below ? 1 : -1;
    normalizeCarets();
    document_->sealUndoStep();
    caretsMoved(before);
}

void EditorView::setMultiLine(bool on) {
    if (!on && carets_.size() > 1) {
        setSelections({carets_[primary_]}, 0);
    }
    if (on != multi_line_) {
        multi_line_ = on;
        Q_EMIT multiLineChanged();
    }
}

void EditorView::run(CommandId command) {
    if (revision_ == 0) {
        return;
    }
    commitComposition();
    const Indentation indentation = document_->indentation();
    switch (command) {
    case CommandId::Undo:
    case CommandId::Redo:
        restore(command == CommandId::Redo);
        break;
    case CommandId::Cut:
    case CommandId::Copy:
        copy(command == CommandId::Cut);
        break;
    case CommandId::Paste:
        paste(QGuiApplication::clipboard()->text());
        break;
    case CommandId::SelectAll:
        selectAll();
        break;
    case CommandId::ShiftRight:
    case CommandId::ShiftLeft:
        apply(shift_lines(text(), selections(), indentation, command == CommandId::ShiftRight),
              true);
        break;
    case CommandId::InsertTab:
        replaceSelections("\t");
        break;
    case CommandId::ToggleComment:
        apply(toggle_comment(text(), selections(), document_->language()), true);
        break;
    case CommandId::UpperCase:
    case CommandId::LowerCase:
    case CommandId::Capitalize:
        changeCase(command);
        break;
    case CommandId::AddCaretAbove:
    case CommandId::AddCaretBelow:
        addCaret(command == CommandId::AddCaretBelow);
        break;
    case CommandId::MultiLine:
        setMultiLine(!multi_line_ && carets_.size() == 1);
        break;
    default:
        if (command == CommandId::Fold || command == CommandId::Unfold ||
            command == CommandId::FoldAll || command == CommandId::UnfoldAll) {
            runFold(command);
        } else {
            runForGit(command);
        }
    }
}

bool EditorView::smartMarkdown() const {
    return smart_markdown_ && document_->language().id == "markdown";
}

bool EditorView::applied(const std::optional<EditPlan>& plan) {
    if (plan) {
        apply(*plan, false);
    }
    return plan.has_value();
}

void EditorView::newLine() {
    const Indentation indentation = document_->indentation();
    const Language& language = document_->language();
    if (!smartMarkdown() ||
        !applied(markdown::new_line(text(), selections(), indentation, language))) {
        apply(new_line(text(), selections(), indentation, language), false);
    }
}

void EditorView::erase(bool forward, Unit unit) {
    if (!forward && unit == Unit::Character && smartMarkdown() &&
        applied(markdown::remove_marker(text(), selections()))) {
        return;
    }
    for (Caret& caret : carets_) {
        if (caret.empty()) {
            caret.anchor = step(caret.caret, forward, unit);
        }
    }
    normalizeCarets();
    if (std::ranges::all_of(carets_, &Caret::empty)) {
        return;
    }
    replaceSelections({});
}

void EditorView::copy(bool cut) {
    std::string content;
    bool first = true;
    for (const Caret& caret : carets_) {
        if (!caret.empty()) {
            content += std::exchange(first, false) ? "" : "\n";
            content += text().substr(caret.begin(), caret.end() - caret.begin());
        }
    }
    if (first) {
        return;
    }
    QGuiApplication::clipboard()->setText(to_qstring(content));
    if (cut) {
        document_->sealUndoStep();
        replaceSelections({});
    }
}

void EditorView::paste(const QString& content) {
    if (content.isEmpty()) {
        return;
    }
    QString plain = content;
    plain.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(u'\r', u'\n');
    document_->sealUndoStep();
    if (smartMarkdown() &&
        applied(markdown::paste_link(text(), selections(), plain.trimmed().toStdString()))) {
        document_->sealUndoStep();
        return;
    }
    const QStringList lines = plain.split(u'\n');
    if (carets_.size() == 1 || static_cast<std::size_t>(lines.size()) != carets_.size()) {
        replaceSelections(plain.toStdString());
        document_->sealUndoStep();
        return;
    }
    // Each caret gets the line that belongs to it.
    const QPointF point = caretPoint();
    std::vector<std::string> parts;
    for (const QString& line : lines) {
        parts.push_back(line.toStdString());
    }
    std::vector<Edit> edits;
    std::vector<Caret> after;
    std::size_t end = 0;
    std::size_t new_end = 0;
    for (std::size_t i = 0; i < carets_.size(); ++i) {
        const Caret& caret = carets_[i];
        edits.push_back({.offset = caret.begin(),
                         .removed = caret.end() - caret.begin(),
                         .inserted = parts[i]});
        new_end += caret.begin() - end + parts[i].size();
        end = caret.end();
        after.push_back(Caret{{.anchor = new_end, .caret = new_end}});
    }
    const std::size_t primary = primary_;
    document_->edit(edits, selections());
    carets_ = std::move(after);
    primary_ = primary;
    document_->sealUndoStep();
    caretsMoved(point);
}

void EditorView::restore(bool redo) {
    const QPointF before = caretPoint();
    if (redo) {
        document_->redo();
    } else {
        document_->undo();
    }
    caretsMoved(before);
}

void EditorView::selectAll() {
    carets_ = {Caret{{.anchor = 0, .caret = text().size()}}};
    primary_ = 0;
    document_->sealUndoStep();
    update(); // the place on the screen stays
    Q_EMIT selectionChanged();
}

bool EditorView::handleShortcut(QKeyEvent* event) {
    if (event->matches(QKeySequence::SelectAll)) {
        selectAll();
    } else if (event->matches(QKeySequence::Copy)) {
        copy(false);
    } else if (event->matches(QKeySequence::Cut)) {
        copy(true);
    } else if (event->matches(QKeySequence::Paste)) {
        paste(QGuiApplication::clipboard()->text());
    } else if (event->matches(QKeySequence::Undo)) {
        restore(false);
    } else if (event->matches(QKeySequence::Redo) ||
               event->keyCombination() == (Qt::ControlModifier | Qt::Key_Y)) {
        restore(true);
    } else if (event->matches(QKeySequence::DeleteStartOfWord)) {
        erase(false, Unit::Word);
    } else if (event->matches(QKeySequence::DeleteEndOfWord)) {
        erase(true, Unit::Word);
    } else {
        return false;
    }
    return true;
}

void EditorView::keyPressEvent(QKeyEvent* event) {
    if (revision_ == 0) {
        event->ignore();
        return;
    }
    if (multi_line_ && event->modifiers() == Qt::ShiftModifier &&
        (event->key() == Qt::Key_Up || event->key() == Qt::Key_Down)) {
        addCaret(event->key() == Qt::Key_Down);
        return;
    }
    if (event->key() == Qt::Key_Menu ||
        (event->key() == Qt::Key_F10 && event->modifiers() == Qt::ShiftModifier)) {
        Q_EMIT menuWanted(caretPoint());
        return;
    }
    if (handleShortcut(event) || handleMotion(event)) {
        return;
    }
    if (event->modifiers() == Qt::AltModifier && event->key() == Qt::Key_Return) {
        replaceSelections("\n"); // without indentation
        return;
    }
    // AltGr can arrive as Ctrl+Alt, so only one of them alone means a shortcut.
    const Qt::KeyboardModifiers modifiers =
        event->modifiers() & (Qt::ControlModifier | Qt::AltModifier);
    const bool shortcut = modifiers == Qt::ControlModifier || modifiers == Qt::AltModifier;
    if (!shortcut) {
        switch (event->key()) {
        case Qt::Key_Backspace:
            erase(false, Unit::Character);
            return;
        case Qt::Key_Delete:
            erase(true, Unit::Character);
            return;
        case Qt::Key_Return:
        case Qt::Key_Enter:
            newLine();
            return;
        case Qt::Key_Tab:
            if (!smartMarkdown() || !applied(markdown::nest(text(), selections(), true))) {
                apply(indent(text(), selections(), document_->indentation()), false);
            }
            return;
        case Qt::Key_Backtab:
            if (!smartMarkdown() || !applied(markdown::nest(text(), selections(), false))) {
                run(CommandId::ShiftLeft);
            }
            return;
        case Qt::Key_Escape:
            if (carets_.size() > 1 || multi_line_) {
                setMultiLine(false);
                return;
            }
            break;
        default:
            break;
        }
        if (is_printable(event->text())) {
            replaceSelections(event->text().toStdString());
            return;
        }
    }
    event->ignore();
}

// ---------------------------------------------------------------- input method

void EditorView::inputMethodEvent(QInputMethodEvent* event) {
    if (revision_ == 0) {
        event->ignore();
        return;
    }
    const QPointF before = caretPoint();
    preedit_.clear();
    preedit_caret_ = 0;
    layouts_.setComposition({});

    if (event->replacementLength() > 0) {
        // The range is relative to the caret, in UTF-16 units, within the line.
        const std::size_t place = carets_[primary_].caret;
        const BlockId id = layouts_.blockOf(place);
        const int column = layouts_.columnOf(id, place) + event->replacementStart();
        carets_ = {Caret{{.anchor = layouts_.offsetOf(id, column),
                          .caret = layouts_.offsetOf(id, column + event->replacementLength())}}};
        primary_ = 0;
    }
    if (!event->commitString().isEmpty() || event->replacementLength() > 0) {
        replaceSelections(event->commitString().toStdString());
    }

    if (!event->preeditString().isEmpty()) {
        if (!std::ranges::all_of(carets_, &Caret::empty)) {
            replaceSelections({});
        }
        preedit_ = event->preeditString();
        preedit_caret_ = static_cast<int>(preedit_.size());
        TextLayouts::Composition composition{
            .text = preedit_, .offset = carets_[primary_].caret, .formats = {}};
        for (const QInputMethodEvent::Attribute& attribute : event->attributes()) {
            if (attribute.type == QInputMethodEvent::Cursor) {
                preedit_caret_ = attribute.start;
            } else if (attribute.type == QInputMethodEvent::TextFormat) {
                composition.formats.append(
                    {.start = attribute.start,
                     .length = attribute.length,
                     .format = attribute.value.value<QTextFormat>().toCharFormat()});
            }
        }
        layouts_.setComposition(std::move(composition));
    }
    ++revision_;
    caretsMoved(before);
}

void EditorView::commitComposition() {
    if (!preedit_.isEmpty()) {
        QGuiApplication::inputMethod()->commit();
    }
}

QVariant EditorView::inputMethodQuery(Qt::InputMethodQuery query) const {
    if (query == Qt::ImEnabled) {
        return true;
    }
    if (query == Qt::ImFont) {
        return font_;
    }
    if (query == Qt::ImHints) {
        return static_cast<int>(Qt::ImhMultiLine);
    }
    if (revision_ == 0) {
        return QQuickItem::inputMethodQuery(query);
    }
    const Caret& caret = carets_[primary_];
    const BlockId id = layouts_.blockOf(caret.caret);
    switch (query) {
    case Qt::ImCursorRectangle:
        return caretRect(caret).value_or(QRectF());
    case Qt::ImSurroundingText:
        return layouts_.at(id).layout->text();
    case Qt::ImCursorPosition:
        return layouts_.columnOf(id, caret.caret);
    case Qt::ImAnchorPosition:
        return layouts_.columnOf(id, caret.anchor);
    case Qt::ImCurrentSelection:
        return to_qstring(
            text().substr(caret.begin(), std::min(caret.end() - caret.begin(), most_offered_text)));
    default:
        return QQuickItem::inputMethodQuery(query);
    }
}

// ---------------------------------------------------------------- mouse

void EditorView::showDrop(QPointF point) {
    if (revision_ != 0) {
        drop_place_ = placeAt(point).offset;
        update();
    }
}

void EditorView::hideDrop() {
    drop_place_.reset();
    update();
}

void EditorView::drop(QPointF point, const QString& text) {
    if (revision_ == 0 || text.isEmpty()) {
        return;
    }
    commitComposition();
    const std::size_t begin = placeAt(point).offset;
    setCaret(begin);
    QString plain = text;
    plain.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(u'\r', u'\n');
    replaceSelections(plain.toStdString());
    document_->sealUndoStep();
    setSelections({{.anchor = begin, .caret = caret()}}, 0); // like other editors
    forceActiveFocus(Qt::MouseFocusReason);
}

void EditorView::mousePressEvent(QMouseEvent* event) {
    forceActiveFocus(Qt::MouseFocusReason);
    if (revision_ == 0) {
        return;
    }
    commitComposition();
    const Place place = placeAt(event->position());
    if (event->button() == Qt::MiddleButton) {
        QClipboard* clipboard = QGuiApplication::clipboard();
        if (clipboard->supportsSelection()) {
            const QString content = clipboard->text(QClipboard::Selection);
            setCaret(place.offset);
            paste(content);
        }
        return;
    }

    if (event->button() == Qt::RightButton) {
        const bool selected = std::ranges::any_of(carets_, [&](const Caret& caret) {
            return !caret.empty() && caret.begin() <= place.offset && place.offset <= caret.end();
        });
        if (!selected) {
            setCaret(place.offset);
        }
        Q_EMIT menuWanted(event->position());
        return;
    }

    const auto interval =
        static_cast<qulonglong>(QGuiApplication::styleHints()->mouseDoubleClickInterval());
    if (clickFold(event->position()) ||
        clickMark(event->position(), text().line_of(place.offset))) {
        return;
    }
    const bool triple = event->timestamp() - last_double_click_time_ < interval &&
                        (event->position() - last_double_click_).manhattanLength() < 6;
    const bool select = event->modifiers().testFlag(Qt::ShiftModifier);
    const bool add = event->modifiers().testFlag(Qt::AltModifier) ||
                     event->modifiers() == (Qt::ControlModifier | Qt::ShiftModifier);
    setKeepMouseGrab(true);
    drag_point_ = event->position();
    if (triple || event->position().x() < gutter_width_) {
        drag_unit_ = Unit::Line;
        drag_origin_ = unitAt(place.offset, Unit::Line);
        dragTo(event->position());
        return;
    }
    if (add) {
        // A click on a caret removes it, if another one stays.
        const auto same = std::ranges::find_if(carets_, [&](const Caret& caret) {
            return caret.empty() && caret.caret == place.offset;
        });
        const QPointF before = caretPoint();
        if (same == carets_.end()) {
            carets_.push_back(Caret{{.anchor = place.offset, .caret = place.offset}});
            primary_ = carets_.size() - 1;
        } else if (carets_.size() > 1) {
            carets_.erase(same);
            primary_ = std::min(primary_, carets_.size() - 1);
        }
        normalizeCarets();
        document_->sealUndoStep();
        caretsMoved(before);
        setKeepMouseGrab(false);
        return;
    }
    drag_unit_ = Unit::Character;
    const std::size_t origin = select ? carets_[primary_].anchor : place.offset;
    drag_origin_ = TextRange{.begin = origin, .end = origin};
    dragTo(event->position());
}

void EditorView::dragTo(QPointF point) {
    if (!drag_origin_) {
        return;
    }
    const QPointF before = caretPoint();
    const Place place = placeAt(point);
    const TextRange unit = unitAt(place.offset, drag_unit_);
    Caret caret;
    if (unit.begin < drag_origin_->begin) {
        caret = Caret{{.anchor = drag_origin_->end, .caret = unit.begin}};
    } else {
        caret =
            Caret{{.anchor = drag_origin_->begin, .caret = std::max(unit.end, drag_origin_->end)}};
        caret.row_end = place.row_end && drag_unit_ == Unit::Character;
    }
    const bool same =
        carets_.size() == 1 && carets_[0] == caret && carets_[0].row_end == caret.row_end;
    if (same) {
        return;
    }
    carets_ = {caret};
    primary_ = 0;
    document_->sealUndoStep();
    caretsMoved(before);
}

void EditorView::mouseMoveEvent(QMouseEvent* event) {
    if (!drag_origin_) {
        return;
    }
    drag_point_ = event->position();
    const bool outside = drag_point_.y() < 0 || drag_point_.y() > height();
    if (outside && !drag_scroll_.isActive()) {
        drag_scroll_.start();
    } else if (!outside) {
        drag_scroll_.stop();
    }
    dragTo(event->position());
}

void EditorView::mouseReleaseEvent(QMouseEvent* /*event*/) {
    setKeepMouseGrab(false);
    mouseUngrabEvent();
    offerPrimarySelection();
}

void EditorView::mouseUngrabEvent() {
    drag_scroll_.stop();
    drag_origin_.reset();
}

void EditorView::mouseDoubleClickEvent(QMouseEvent* event) {
    if (revision_ == 0 || event->button() != Qt::LeftButton) {
        return;
    }
    last_double_click_ = event->position();
    last_double_click_time_ = event->timestamp();
    setKeepMouseGrab(true);
    drag_unit_ = Unit::Word;
    drag_origin_ = unitAt(placeAt(event->position()).offset, Unit::Word);
    dragTo(event->position());
}

// The text that a click with the middle button pastes, in all programs.
void EditorView::offerPrimarySelection() const {
    const Caret& caret = carets_[primary_];
    QClipboard* clipboard = QGuiApplication::clipboard();
    if (!caret.empty() && clipboard->supportsSelection() &&
        caret.end() - caret.begin() <= most_offered_text) {
        clipboard->setText(to_qstring(text().substr(caret.begin(), caret.end() - caret.begin())),
                           QClipboard::Selection);
    }
}

void EditorView::wheelEvent(QWheelEvent* event) {
    if (event->modifiers().testFlag(Qt::ControlModifier)) {
        event->ignore(); // zoom, in the window
        return;
    }
    Q_EMIT scrolledByUser();
    if (!event->pixelDelta().isNull()) { // touchpad: follow the fingers
        wheel_glide_.stop();
        scrollBy(-event->pixelDelta().x(), -event->pixelDelta().y());
        return;
    }
    const QPointF steps = QPointF(event->angleDelta()) / 120.0;
    if (steps.x() != 0) {
        scrollBy(-steps.x() * lines_per_wheel_step * lineHeight(), 0);
    }
    if (steps.y() != 0) {
        // The way that is left of the last step comes on top of this one.
        const bool running = wheel_glide_.state() == QAbstractAnimation::Running;
        const double left = running ? wheel_target_ - wheel_done_ : 0;
        wheel_target_ = left - (steps.y() * lines_per_wheel_step * lineHeight());
        wheel_done_ = 0;
        wheel_glide_.stop();
        wheel_glide_.setStartValue(0.0);
        wheel_glide_.setEndValue(wheel_target_);
        wheel_glide_.start();
    }
}

void EditorView::focusInEvent(QFocusEvent* event) {
    QQuickItem::focusInEvent(event);
    restartBlink();
}

void EditorView::focusOutEvent(QFocusEvent* event) {
    QQuickItem::focusOutEvent(event);
    restartBlink();
}

} // namespace ord
