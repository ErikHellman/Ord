// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "picker.h"

#include "fuzzy.h"

#include <algorithm>
#include <limits>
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
    const Entry& entry = entries_[rows_[static_cast<std::size_t>(index.row())].entry];
    switch (role) {
    case Qt::DisplayRole:
        return entry.title;
    case TitleRole:
        return marked(entry, false);
    case DetailRole:
        return marked(entry, true);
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

// Keys are found by their name too, and words can be in the title and in the detail.
static void all_words(const Picker::Entry& entry, QString& text) {
    text.resize(0); // keeps its memory
    text.append(entry.title).append(u' ').append(entry.detail).append(u' ');
    for (qsizetype i = 0; i < entry.keys.size(); ++i) {
        text.append(i > 0 ? u"+" : u"").append(entry.keys.at(i));
    }
}

// Only for the rows on the screen.
QString Picker::marked(const Entry& entry, bool detail) const {
    const QString& text = detail ? entry.detail : entry.title;
    const FuzzyQuery query(found_);
    const auto title = query.match(entry.title);
    if (title) {
        return marked_html(text, detail ? QList<qsizetype>() : title->places);
    }
    QString words;
    all_words(entry, words);
    const auto both = query.match(words);
    QList<qsizetype> places;
    const qsizetype begin = detail ? entry.title.size() + 1 : 0;
    for (const qsizetype place : both ? both->places : QList<qsizetype>()) {
        if (place >= begin && place < begin + text.size()) {
            places.append(place - begin);
        }
    }
    return marked_html(text, places);
}

void Picker::find() {
    beginResetModel();
    rows_.clear();
    QString query = text_.trimmed();
    const bool commands = mode_ == Mode::Everything && query.startsWith(u'>');
    const bool help = mode_ == Mode::Everything && query.startsWith(u'?');
    if (commands || help) {
        query = query.sliced(1).trimmed();
    }
    found_ = query;
    const FuzzyQuery fuzzy(query);
    QString words;
    for (std::size_t i = 0; i < entries_.size() && message_.isEmpty(); ++i) {
        const Entry& entry = entries_[i];
        if ((commands && entry.document) || (help && !entry.article)) {
            continue;
        }
        if (entry.article) { // They have their order.
            rows_.push_back({.entry = i, .score = std::numeric_limits<int>::min()});
            continue;
        }
        if (query.isEmpty()) {
            if (!entry.only_found) {
                rows_.push_back({.entry = i});
            }
            continue;
        }
        auto score = fuzzy.score(entry.title);
        if (score) {
            *score += in_title;
        } else {
            all_words(entry, words);
            score = fuzzy.score(words);
        }
        const bool complete = std::ranges::any_of(entry.names, [&](const QString& name) {
            return name.compare(query, Qt::CaseInsensitive) == 0;
        });
        if (has_typed_ && i == 0) {
            rows_.push_back({.entry = i, .score = std::numeric_limits<int>::max()});
        } else if (score || complete) {
            rows_.push_back({.entry = i,
                             .score = score.value_or(0) + (complete ? complete_name : 0) +
                                      (entry.document ? is_document : 0)});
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

void Picker::setEntries(const QString& hint, std::vector<Entry> entries) {
    hint_ = hint;
    has_typed_ = false;
    entries_ = std::move(entries);
    text_.clear();
    message_.clear();
    failed_ = false;
    find();
    Q_EMIT hintChanged();
    Q_EMIT textChanged();
    Q_EMIT messageChanged();
}

void Picker::setMessage(const QString& message, bool failed) {
    message_ = message;
    failed_ = failed;
    find();
    Q_EMIT messageChanged();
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
    if (waits_) {
        Q_EMIT textChanged();
        return;
    }
    if (std::exchange(has_typed_, false)) {
        entries_.erase(entries_.begin());
    }
    if (auto entry = typed ? typed(text) : std::nullopt) {
        has_typed_ = true;
        entries_.insert(entries_.begin(), std::move(*entry));
    }
    std::erase_if(entries_, [](const Entry& entry) { return entry.article; });
    if (articles && !text.startsWith(u'>') && !text.startsWith(u':')) {
        const bool only = text.startsWith(u'?');
        const QString query = (only ? text.sliced(1) : text).trimmed();
        if (only || query.size() > 2) {
            std::ranges::move(articles(query, only), std::back_inserter(entries_));
        }
    }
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
    if (waits_ || (mode_ == Mode::Remote && !message_.isEmpty())) {
        return;
    }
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
    if (entry.stays) {
        const auto go = entry.run; // It replaces the entries.
        go();
        return;
    }
    const auto run = (aside || aside_) && entry.run_aside ? entry.run_aside : entry.run;
    Q_EMIT closed();
    if (run) {
        run();
    }
}

void Picker::cancel() {
    if (left) {
        left(text_);
    }
    if (std::exchange(changed_, false) && restore) {
        restore();
    }
    Q_EMIT closed();
}

} // namespace ord
