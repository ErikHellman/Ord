// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "picker.h"

#include "fuzzy.h"

#include <algorithm>
#include <utility>

namespace ord {
namespace {

constexpr int complete_name = 10'000;
constexpr int in_title = 40;
constexpr int is_document = 5;

} // namespace

Picker::Picker(Mode mode, QString hint, std::vector<Entry> entries, QObject* parent)
    : QAbstractListModel(parent), mode_(mode), hint_(std::move(hint)),
      entries_(std::move(entries)) {
    find();
}

int Picker::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : count();
}

QVariant Picker::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= count()) {
        return {};
    }
    const Row& row = rows_[static_cast<std::size_t>(index.row())];
    const Entry& entry = entries_[row.entry];
    switch (role) {
    case Qt::DisplayRole:
        return entry.title;
    case TitleRole:
        return row.title;
    case DetailRole:
        return row.detail;
    case KeysRole:
        return entry.keys;
    case CheckedRole:
        return entry.checked;
    case SectionRole:
        return entry.section;
    default:
        return {};
    }
}

QHash<int, QByteArray> Picker::roleNames() const {
    return {{Qt::DisplayRole, "name"}, {TitleRole, "title"},     {DetailRole, "detail"},
            {KeysRole, "keys"},        {CheckedRole, "checked"}, {SectionRole, "section"}};
}

void Picker::find() {
    beginResetModel();
    rows_.clear();
    const QString query = text_.trimmed();
    for (std::size_t i = 0; i < entries_.size() && message_.isEmpty(); ++i) {
        const Entry& entry = entries_[i];
        Row row{.entry = i, .title = {}, .detail = {}};
        if (query.isEmpty()) {
            if (entry.only_found) {
                continue;
            }
            row.title = entry.title.toHtmlEscaped();
            row.detail = entry.detail.toHtmlEscaped();
            rows_.push_back(std::move(row));
            continue;
        }
        const auto title = fuzzy_match(query, entry.title);
        // Keys are found by their name too, and words can be in the title and in the detail.
        const QString more = entry.detail + u' ' + entry.keys.join(u'+');
        const auto both = title ? std::nullopt : fuzzy_match(query, entry.title + u' ' + more);
        if (title) {
            row.score = title->score + in_title;
            row.title = marked_html(entry.title, title->places);
        } else if (both) {
            row.score = both->score;
            QList<qsizetype> in_name;
            QList<qsizetype> in_detail;
            const qsizetype detail = entry.title.size() + 1;
            for (const qsizetype place : both->places) {
                if (place < entry.title.size()) {
                    in_name.append(place);
                } else if (place >= detail && place < detail + entry.detail.size()) {
                    in_detail.append(place - detail);
                }
            }
            row.title = marked_html(entry.title, in_name);
            row.detail = marked_html(entry.detail, in_detail);
        }
        const bool complete = std::ranges::any_of(entry.names, [&](const QString& name) {
            return name.compare(query, Qt::CaseInsensitive) == 0;
        });
        if (complete) {
            row.score += complete_name;
        }
        if (title || both || complete) {
            row.score += entry.document ? is_document : 0;
            if (row.title.isEmpty()) {
                row.title = entry.title.toHtmlEscaped();
            }
            if (row.detail.isEmpty()) {
                row.detail = entry.detail.toHtmlEscaped();
            }
            rows_.push_back(std::move(row));
        }
    }
    if (!query.isEmpty() && !sections()) { // the keys stay in their groups
        std::ranges::stable_sort(rows_, std::greater(), &Row::score);
    }
    endResetModel();
    current_ = rows_.empty() ? -1 : 0;
    if (query.isEmpty() && mode_ == Mode::Languages) {
        const auto checked = std::ranges::find_if(
            rows_, [this](const Row& row) { return entries_[row.entry].checked; });
        current_ = checked != rows_.end() ? static_cast<int>(checked - rows_.begin()) : current_;
    }
    Q_EMIT countChanged();
    Q_EMIT currentChanged();
}

void Picker::setFound(std::vector<Entry> entries) {
    std::erase_if(entries_, [](const Entry& entry) { return entry.only_found; });
    std::ranges::move(entries, std::back_inserter(entries_));
    if (!text_.isEmpty()) {
        const int current = current_;
        find();
        setCurrent(std::min(current, count() - 1));
    }
}

void Picker::setText(const QString& text) {
    if (text == text_) {
        return;
    }
    text_ = text;
    LineAnswer answer;
    const bool line = mode_ == Mode::Everything && goToLine && text.startsWith(u':');
    if (line) {
        changed_ = true;
        answer = goToLine(QStringView(text_).sliced(1));
    } else if (std::exchange(changed_, false) && restore) {
        restore();
    }
    message_ = answer.message;
    failed_ = answer.failed;
    find();
    Q_EMIT messageChanged();
    Q_EMIT textChanged();
}

void Picker::setCurrent(int row) {
    if (row != current_ && row >= 0 && row < count()) {
        current_ = row;
        Q_EMIT currentChanged();
    }
}

void Picker::step(bool down) {
    if (count() == 0) {
        return;
    }
    setCurrent((current_ + (down ? 1 : count() - 1)) % count());
    const Entry& entry = entries_[rows_[static_cast<std::size_t>(current_)].entry];
    if (entry.preview) {
        changed_ = true;
        entry.preview();
    } else if (std::exchange(changed_, false) && restore) {
        restore();
    }
}

void Picker::choose(int row, bool aside) {
    if (!message_.isEmpty()) {
        if (!failed_) {
            changed_ = false; // stays at the line
        }
        cancel();
        return;
    }
    if (row < 0 || row >= count()) {
        return;
    }
    if (std::exchange(changed_, false) && restore) {
        restore();
    }
    const Entry& entry = entries_[rows_[static_cast<std::size_t>(row)].entry];
    const auto run = (aside || aside_) && entry.run_aside ? entry.run_aside : entry.run;
    Q_EMIT closed();
    if (run) {
        run();
    }
}

void Picker::cancel() {
    if (std::exchange(changed_, false) && restore) {
        restore();
    }
    Q_EMIT closed();
}

} // namespace ord
