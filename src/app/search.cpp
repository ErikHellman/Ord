// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "search.h"

#include <QCoreApplication>
#include <QLocale>

#include <algorithm>

namespace ord {
namespace {

constexpr std::size_t most_matches = 1'000'000;
constexpr std::size_t longest_selection = 200; // that becomes the search text
constexpr int edit_delay_ms = 80;

// The find bar of a new tab starts with the last search text.
SearchQuery& last_query() {
    static SearchQuery query;
    return query;
}

QString number(std::size_t value) {
    return QLocale().toString(qulonglong{value});
}

} // namespace

Search::Search(Document* document) : document_(document), query_(last_query()) {
    delay_.setSingleShot(true);
    delay_.setInterval(edit_delay_ms);
    connect(&delay_, &QTimer::timeout, this, &Search::start);
    connect(document, &Document::edited, this, &Search::documentEdited);
    connect(document, &Document::loadedChanged, this, [this] {
        fresh_ = false;
        if (open_) {
            start();
        }
    });
    compile();
}

Search::~Search() {
    stop_.request_stop();
}

template <typename Work, typename Then>
void Search::inBackground(Work work, Then then) {
    stop_.request_stop();
    stop_ = {};
    worker_.run([work = std::move(work), then = std::move(then), stop = stop_.get_token(),
                 self = QPointer<Search>(this)] mutable {
        auto result = std::make_shared<decltype(work(stop))>(work(stop));
        QMetaObject::invokeMethod(
            QCoreApplication::instance(),
            [self = std::move(self), then = std::move(then), stop, result] mutable {
                if (self && !stop.stop_requested()) {
                    then(std::move(*result));
                }
            },
            Qt::QueuedConnection);
    });
}

// ---------------------------------------------------------------- query

void Search::setText(const QString& text) {
    SearchQuery query = query_;
    query.text = text.toStdString();
    setQuery(std::move(query));
}

void Search::setMatchCase(bool match_case) {
    SearchQuery query = query_;
    query.match_case = match_case;
    setQuery(std::move(query));
}

void Search::setRegex(bool regex) {
    SearchQuery query = query_;
    query.regex = regex;
    setQuery(std::move(query));
}

void Search::setReplacement(const QString& replacement) {
    if (replacement_ != replacement.toStdString()) {
        replacement_ = replacement.toStdString();
        Q_EMIT replacementChanged();
        Q_EMIT statusChanged();
    }
}

void Search::compile() {
    pattern_.reset();
    error_.clear();
    if (!query_.text.empty()) {
        if (auto pattern = Pattern::compile(query_)) {
            pattern_ = std::move(*pattern);
        } else {
            error_ = pattern.error();
        }
    }
}

void Search::setQuery(SearchQuery query) {
    if (query == query_) {
        return;
    }
    if (current_) { // a longer text stays at the match that it already has
        origin_ = matches_.list[*current_].begin;
    }
    query_ = std::move(query);
    last_query() = query_;
    message_.clear();
    compile();
    Q_EMIT queryChanged();
    fresh_ = false;
    jump_ = true;
    if (open_) {
        start();
    }
}

QString Search::status() const {
    if (query_.text.empty()) {
        return {};
    }
    if (!error_.empty()) {
        return tr("Invalid pattern");
    }
    if (replacing_) {
        return tr("Replacing…");
    }
    if (!message_.isEmpty()) {
        return message_;
    }
    if (replace_open_ && pattern_ && !pattern_->check_replacement(replacement_)) {
        return tr("No such group");
    }
    if (matches_.list.empty()) {
        return running_               ? tr("Searching…")
               : matches_.too_complex ? tr("Too complex")
                                      : tr("No matches");
    }
    const QString count =
        number(matches_.list.size()) + (matches_.more || matches_.too_complex ? u"+" : u"");
    return current_ ? tr("%1 of %2").arg(number(*current_ + 1), count)
                    : tr("%1 matches", nullptr, static_cast<int>(matches_.list.size())).arg(count);
}

bool Search::failed() const {
    return !error_.empty() ||
           (fresh_ && matches_.list.empty() && !query_.text.empty() && message_.isEmpty());
}

// ---------------------------------------------------------------- bar

Selection Search::selection() const {
    const ViewState& view = document_->view;
    return view.primary < view.selections.size() ? view.selections[view.primary] : Selection{};
}

std::string Search::selectedText() const {
    const Selection selected = selection();
    const std::size_t size = selected.end() - selected.begin();
    if (size == 0 || size > longest_selection || selected.end() > document_->text().size()) {
        return {};
    }
    std::string text = document_->text().substr(selected.begin(), size);
    return text.contains('\n') ? std::string() : text;
}

void Search::continueFrom(const Search& other) {
    query_ = other.query_;
    replacement_ = other.replacement_;
    replace_open_ = other.replace_open_;
    open_ = other.open_;
    compile();
    if (open_) {
        start();
    }
    Q_EMIT openChanged();
}

void Search::openBar(bool replace) {
    replace_open_ = replace_open_ || replace;
    if (!std::exchange(open_, true)) {
        origin_ = selection().begin();
        seen_ = selection();
        current_.reset();
        if (const std::string selected = selectedText(); !selected.empty() && !query_.regex) {
            SearchQuery query = query_;
            query.text = selected;
            setQuery(std::move(query));
        }
        jump_ = true;
        if (fresh_) {
            finished(std::move(matches_));
        } else if (!running_) {
            start();
        }
    }
    Q_EMIT openChanged();
    Q_EMIT focusWanted();
}

void Search::setReplaceOpen(bool open) {
    if (open != replace_open_) {
        replace_open_ = open;
        Q_EMIT openChanged();
        Q_EMIT statusChanged();
    }
}

void Search::close() {
    if (!open_) {
        return;
    }
    open_ = false;
    delay_.stop();
    Q_EMIT openChanged();
    Q_EMIT matchesChanged();
    if (current_ && fresh_ && selection() == seen_) {
        showMatch(*current_); // now selects it
    }
}

void Search::useSelection() {
    if (const std::string selected = selectedText(); !selected.empty()) {
        // The characters as they are, not as a pattern.
        setQuery({.text = selected, .match_case = query_.match_case, .regex = false});
        jump_ = false;
    }
}

// ---------------------------------------------------------------- search

void Search::start() {
    delay_.stop();
    replacing_ = false;
    if (!pattern_ || !document_->loaded()) {
        stop_.request_stop();
        running_ = false;
        finished({});
        return;
    }
    running_ = true;
    inBackground(
        [pattern = *pattern_, text = document_->buffer().snapshot()](const std::stop_token& stop) {
            return pattern.find_all(text, most_matches, stop);
        },
        [this](Matches&& matches) {
            running_ = false;
            finished(std::move(matches));
        });
    Q_EMIT statusChanged();
}

void Search::finished(Matches matches) {
    matches_ = std::move(matches);
    fresh_ = true;
    current_.reset();
    const auto& list = matches_.list;
    const auto at = std::ranges::lower_bound(list, origin_, {}, &Match::begin);
    if (std::exchange(jump_, false)) {
        if (!list.empty() && pending_ == Action::None) {
            showMatch(at != list.end() ? static_cast<std::size_t>(at - list.begin()) : 0);
        }
    } else if (at != list.end() && at->begin == origin_ && selection() == seen_) {
        current_ = static_cast<std::size_t>(at - list.begin());
    }
    Q_EMIT matchesChanged();
    Q_EMIT statusChanged();
    if (const Action action = std::exchange(pending_, Action::None); action != Action::None) {
        step(action);
    }
}

void Search::step(Action action) {
    message_.clear();
    if (!pattern_) {
        if (query_.text.empty()) {
            openBar(false);
        }
        return;
    }
    if (!fresh_ || replacing_) {
        if (!replacing_) {
            pending_ = action;
            if (!running_) {
                start();
            }
        }
        return;
    }
    const auto& list = matches_.list;
    if (list.empty()) {
        Q_EMIT statusChanged();
        return;
    }
    const bool stays = current_ && selection() == seen_;
    if (action == Action::Replace && stays) {
        replaceCurrent();
        return;
    }
    const std::size_t count = list.size();
    if (stays) {
        showMatch(action == Action::Previous ? (*current_ + count - 1) % count
                                             : (*current_ + 1) % count);
        return;
    }
    const Selection selected = selection();
    std::size_t index = 0;
    if (action == Action::Previous) {
        const auto after = std::ranges::upper_bound(list, selected.begin(), {}, &Match::end);
        index = static_cast<std::size_t>(after - list.begin()) + count - 1;
    } else {
        const std::size_t from = action == Action::Replace ? selected.begin() : selected.end();
        const auto at = std::ranges::lower_bound(list, from, {}, &Match::begin);
        index = static_cast<std::size_t>(at - list.begin());
    }
    showMatch(index % count);
}

void Search::showMatch(std::size_t index) {
    current_ = index;
    const Match match = matches_.list[index];
    origin_ = match.begin;
    Q_EMIT matchShown(match, !open_);
    seen_ = selection();
    Q_EMIT matchesChanged();
    Q_EMIT statusChanged();
}

void Search::documentEdited(const Text& /*old*/, const Change& change) {
    message_.clear();
    fresh_ = false;
    if (running_ || replacing_) {
        stop_.request_stop();
        running_ = false;
        replacing_ = false;
    }
    if (!open_) {
        return;
    }
    // Until the next search is ready, the marks move with their text.
    const std::size_t removed_end = change.offset + change.removed;
    std::optional<std::size_t> current;
    std::size_t kept = 0;
    for (std::size_t i = 0; i < matches_.list.size(); ++i) {
        Match match = matches_.list[i];
        if (match.end > change.offset && match.begin < removed_end) {
            continue;
        }
        if (match.begin >= removed_end) {
            match.begin = match.begin - change.removed + change.inserted;
            match.end = match.end - change.removed + change.inserted;
        }
        if (current_ == i) {
            current = kept;
        }
        matches_.list[kept++] = match;
    }
    matches_.list.resize(kept);
    current_ = current;
    origin_ = moved(origin_, change);
    Q_EMIT matchesChanged();
    Q_EMIT statusChanged();
    delay_.start();
}

// ---------------------------------------------------------------- replace

void Search::replaceCurrent() {
    if (!current_ || !pattern_) {
        return;
    }
    const Match match = matches_.list[*current_];
    const auto content = pattern_->replacement(document_->text(), match, replacement_);
    if (!content) {
        Q_EMIT statusChanged();
        return;
    }
    const Edit edit{
        .offset = match.begin, .removed = match.end - match.begin, .inserted = *content};
    document_->sealUndoStep();
    document_->edit({&edit, 1}, document_->view.selections);
    document_->sealUndoStep();
    // An empty match must not be found again at the same place.
    origin_ = match.begin + content->size() + (match.begin == match.end ? 1 : 0);
    current_.reset();
    jump_ = true;
    start();
}

void Search::replaceAll() {
    if (!pattern_ || replacing_ || !pattern_->check_replacement(replacement_)) {
        return;
    }
    replacing_ = true;
    running_ = false;
    pending_ = Action::None;
    delay_.stop();
    const Text before = document_->buffer().snapshot();
    inBackground(
        [pattern = *pattern_, before, with = replacement_](const std::stop_token& stop) {
            return pattern.replace_all(before, with, stop);
        },
        [this, before](std::optional<Replacements>&& result) { applyAll(before, result); });
    Q_EMIT statusChanged();
}

void Search::applyAll(const Text& before, const std::optional<Replacements>& result) {
    replacing_ = false;
    // If the text changed in the meantime, nothing is replaced.
    if (result && result->count > 0 && document_->text().same_as(before)) {
        document_->sealUndoStep();
        document_->edit(result->edits, document_->view.selections);
        document_->sealUndoStep();
        message_ = tr("%1 replaced").arg(number(result->count));
        current_.reset();
        origin_ = selection().begin();
    }
    start();
}

} // namespace ord
