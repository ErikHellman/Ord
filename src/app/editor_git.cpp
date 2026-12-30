// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
// The marks for changes since the last commit, and the column with the people.
#include "editor_view.h"
#include "git_file.h"

#include <QCursor>
#include <QFontMetricsF>

#include <algorithm>
#include <cmath>
#include <utility>

namespace ord {
namespace {

constexpr double mark_room = 10; // without line numbers
constexpr double widest_column = 1.0 / 3;
constexpr int card_wait_ms = 450;

} // namespace

void EditorView::setGit(GitFile* git) {
    if (git == git_) {
        return;
    }
    if (git_ != nullptr) {
        git_->disconnect(this);
    }
    git_ = git;
    if (git != nullptr) {
        connect(git, &GitFile::changesChanged, this, [this] {
            setShownChange(-1);
            update();
        });
        connect(git, &GitFile::blameChanged, this, &EditorView::updateBlame);
    }
    setShownChange(-1);
    updateBlame();
    Q_EMIT gitChanged();
}

void EditorView::setChangeMarks(bool shown) {
    if (shown != change_marks_) {
        change_marks_ = shown;
        setShownChange(-1);
        updateColumns();
        Q_EMIT changeMarksChanged();
    }
}

void EditorView::setShownChange(int change) {
    if (change != shown_change_) {
        shown_change_ = change;
        Q_EMIT shownChangeChanged();
    }
}

void EditorView::setCardLine(int line) {
    card_wait_.stop();
    if (line != card_line_) {
        card_line_ = line;
        Q_EMIT cardLineChanged();
    }
}

double EditorView::lineTop(int line) const {
    if (!started_ || line < 0) {
        return 0;
    }
    if (static_cast<std::size_t>(line) >= text().line_count()) {
        const BlockId last = layouts_.blockOf(text().size());
        return topOf(last).value_or(2 * height()) + layouts_.height(last);
    }
    const BlockId id{.line = static_cast<std::size_t>(line)};
    return topOf(id).value_or(id < top_ ? -height() : 2 * height());
}

// The text stays where it is when a column comes or goes.
void EditorView::updateColumns() {
    if (!started_) {
        return;
    }
    const std::size_t top = layouts_.at(top_).begin;
    const double hidden = top_hidden_;
    const double before = gutter_width_;
    updateWidths();
    if (gutter_width_ != before) {
        showTop(top, wrap_ ? 0 : hidden);
        updateInputMethod(Qt::ImCursorRectangle);
        Q_EMIT scrolled();
    }
    update();
}

void EditorView::updateBlame() {
    setCardLine(-1);
    blame_labels_.clear();
    if (git_ != nullptr && git_->blameShown() && git_->blamed()) {
        for (const GitBlame::Commit& commit : git_->blame().commits) {
            blame_labels_.push_back(commit.committed()
                                        ? QString::fromStdString(commit.author + "  " + commit.mail)
                                        : tr("Not committed yet"));
        }
    }
    measureBlame();
    updateColumns();
}

void EditorView::measureBlame() {
    blame_wanted_ = 0;
    if (blame_labels_.empty()) {
        return;
    }
    const QFontMetricsF metrics(font_);
    double widest = metrics.horizontalAdvance(tr("Not committed yet"));
    for (const QString& label : blame_labels_) {
        widest = std::max(widest, metrics.horizontalAdvance(label));
    }
    blame_wanted_ = widest + (2 * layouts_.characterWidth());
}

double EditorView::wantedBlameWidth() const {
    return std::floor(std::min(blame_wanted_, width() * widest_column));
}

QString EditorView::blameLabel(std::size_t line) const {
    if (line + 1 == text().line_count() && text().line_start(line) == text().size()) {
        return {}; // no line for git
    }
    const std::uint32_t commit =
        git_ != nullptr ? git_->blame().commitOfLine(line) : GitBlame::none;
    const QString label =
        commit < blame_labels_.size() ? blame_labels_[commit] : tr("Not committed yet");
    return QFontMetricsF(font_).elidedText(label, Qt::ElideRight,
                                           blame_width_ - (2 * layouts_.characterWidth()));
}

double EditorView::markRoom() const {
    return change_marks_ && !line_numbers_ && git_ != nullptr ? mark_room : 0;
}

bool EditorView::clickMark(QPointF point, std::size_t line) {
    if (!change_marks_ || git_ == nullptr || point.x() >= gutter_width_ ||
        point.x() < gutter_width_ - std::max(mark_room, 2 * layouts_.characterWidth())) {
        return false;
    }
    const int change = git_->changeAt(line);
    if (change < 0) {
        return false;
    }
    setShownChange(change == shown_change_ ? -1 : change);
    return true;
}

void EditorView::runForGit(CommandId command) {
    if (git_ == nullptr || revision_ == 0) {
        return;
    }
    const std::size_t line = text().line_of(caret());
    switch (command) {
    case CommandId::ShowBlame:
        if (!git_->blameShown()) {
            git_->setBlameShown(true);
        }
        setCardLine(std::cmp_equal(card_line_, line) ? -1 : static_cast<int>(line));
        break;
    case CommandId::ShowChange: {
        const int change = git_->changeAt(line);
        setShownChange(change == shown_change_ ? -1 : change);
        break;
    }
    case CommandId::RevertChange:
        git_->revert(git_->changeAt(line));
        break;
    case CommandId::NextChange:
    case CommandId::PreviousChange:
        goToChange(git_->nextChange(line, command == CommandId::NextChange));
        break;
    default:
        break;
    }
}

void EditorView::goToChange(int change) {
    if (git_ == nullptr || change < 0) {
        return;
    }
    const bool shown = shown_change_ >= 0;
    goTo(static_cast<std::size_t>(git_->firstLine(change)) + 1, 1);
    if (shown) { // the card goes along
        setShownChange(change);
    }
}

void EditorView::hoverMoveEvent(QHoverEvent* event) {
    const double x = event->position().x();
    const bool in_gutter = x < gutter_width_;
    setCursor(in_gutter ? Qt::ArrowCursor : Qt::IBeamCursor);
    const int row_line = in_gutter && revision_ != 0 && canFold()
                             ? static_cast<int>(text().line_of(placeAt(event->position()).offset))
                             : -1;
    if (row_line != hovered_row_line_) { // the arrows
        hovered_row_line_ = row_line;
        update();
    }
    int line = -1;
    if (x < blame_width_ && revision_ != 0) {
        line = static_cast<int>(text().line_of(placeAt(event->position()).offset));
    }
    if (line != hovered_line_) {
        hovered_line_ = line;
        if (card_from_pointer_) {
            setCardLine(-1);
            card_from_pointer_ = false;
        }
        if (line >= 0) {
            card_wait_.start(card_wait_ms);
        } else {
            card_wait_.stop();
        }
    }
    QQuickItem::hoverMoveEvent(event);
}

void EditorView::hoverLeaveEvent(QHoverEvent* event) {
    hovered_line_ = -1;
    if (hovered_row_line_ != -1) {
        hovered_row_line_ = -1;
        update();
    }
    card_wait_.stop();
    if (card_from_pointer_) {
        setCardLine(-1);
        card_from_pointer_ = false;
    }
    QQuickItem::hoverLeaveEvent(event);
}

} // namespace ord
