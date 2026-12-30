// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "large_file.h"

#include "core/piped_input.h"

#include <QCoreApplication>
#include <QLocale>
#include <QPointer>

#include <algorithm>
#include <chrono>
#include <unistd.h>

namespace ord {
namespace {

using namespace std::chrono_literals;

constexpr auto look_interval = 250ms;
constexpr std::size_t most_matches = 1'000'000;

// Runs `then` in the thread of the window, if the object is still there.
template <typename Object, typename Then>
void post(const QPointer<Object>& object, Then then) {
    QMetaObject::invokeMethod(
        QCoreApplication::instance(),
        [object, then = std::move(then)] mutable {
            if (object) {
                then();
            }
        },
        Qt::QueuedConnection);
}

} // namespace

// ---------------------------------------------------------------- find

LargeFind::LargeFind(LargeFile* file) : file_(file) {}

LargeFind::~LargeFind() {
    stop_.request_stop();
}

void LargeFind::setQuery(SearchQuery query) {
    if (query == query_) {
        return;
    }
    query_ = std::move(query);
    Q_EMIT queryChanged();
    restart();
}
void LargeFind::setText(const QString& text) {
    SearchQuery query = query_;
    query.text = text.toStdString();
    setQuery(std::move(query));
}
void LargeFind::setMatchCase(bool match_case) {
    SearchQuery query = query_;
    query.match_case = match_case;
    setQuery(std::move(query));
}
void LargeFind::setRegex(bool regex) {
    SearchQuery query = query_;
    query.regex = regex;
    setQuery(std::move(query));
}

void LargeFind::setOnlyMatches(bool only) {
    if (only != only_matches_) {
        only_matches_ = only;
        Q_EMIT filterChanged();
    }
}

void LargeFind::openBar(const QString& text) {
    if (!text.isEmpty() && !text.contains(u'\n')) {
        setText(text);
    }
    if (!std::exchange(open_, true)) {
        Q_EMIT openChanged();
        Q_EMIT filterChanged();
        restart();
    }
    Q_EMIT focusWanted();
}

void LargeFind::close() {
    if (std::exchange(open_, false)) {
        stop_.request_stop();
        ++generation_;
        running_ = false;
        Q_EMIT openChanged();
        Q_EMIT filterChanged();
        Q_EMIT matchesChanged();
    }
}

void LargeFind::restart() {
    stop_.request_stop();
    ++generation_;
    running_ = false;
    matches_.clear();
    lines_.clear();
    current_.reset();
    searched_ = 0;
    more_ = false;
    too_complex_ = false;
    pattern_.reset();
    error_.clear();
    if (!query_.text.empty()) {
        if (auto pattern = Pattern::compile(query_)) {
            pattern_ = std::move(*pattern);
        } else {
            error_ = QString::fromStdString(pattern.error());
        }
    }
    Q_EMIT matchesChanged();
    Q_EMIT filterChanged();
    if (open_ && pattern_) {
        search();
    }
    Q_EMIT statusChanged();
}

// Goes on where the last search ended.
void LargeFind::search() {
    if (!pattern_) {
        return;
    }
    stop_ = {};
    running_ = true;
    worker_.run([self = QPointer(this), text = file_->text(), pattern = *pattern_, from = searched_,
                 generation = generation_, limit = most_matches - matches_.size(),
                 stop = stop_.get_token()] {
        text->find(pattern, from, limit, stop, [&](LargeText::Found found) {
            auto part = std::make_shared<LargeText::Found>(std::move(found));
            post(self, [self, part, generation] {
                if (self->generation_ == generation) {
                    self->add(std::move(*part));
                }
            });
            return !stop.stop_requested();
        });
        post(self, [self, generation] {
            if (self->generation_ == generation) {
                self->running_ = false;
                Q_EMIT self->statusChanged();
                self->fileGrew(); // in the meantime
            }
        });
    });
}

void LargeFind::add(LargeText::Found found) {
    const bool first = matches_.empty() && !found.matches.empty();
    matches_.insert(matches_.end(), found.matches.begin(), found.matches.end());
    lines_.insert(lines_.end(), found.lines.begin(), found.lines.end());
    searched_ = found.searched;
    more_ = found.more;
    too_complex_ = found.too_complex;
    Q_EMIT matchesChanged();
    if (first && !filters()) {
        current_ = 0;
        Q_EMIT matchShown(matches_.front());
    }
    Q_EMIT statusChanged();
}

void LargeFind::step(int by) {
    if (matches_.empty()) {
        return;
    }
    const std::size_t last = matches_.size() - 1;
    if (!current_) {
        current_ = by > 0 ? 0 : last;
    } else if (by > 0) {
        current_ = *current_ == last ? 0 : *current_ + 1;
    } else {
        current_ = *current_ == 0 ? last : *current_ - 1;
    }
    Q_EMIT matchShown(matches_[*current_]);
    Q_EMIT statusChanged();
}

void LargeFind::fileGrew() {
    if (!open_ || !pattern_ || running_ || more_ || too_complex_ ||
        searched_ >= file_->text()->size()) {
        return;
    }
    // The last line can be longer now.
    const std::uint64_t line = file_->text()->line_start(searched_);
    while (!matches_.empty() && matches_.back().begin >= line) {
        matches_.pop_back();
    }
    while (!lines_.empty() && lines_.back() >= line) {
        lines_.pop_back();
    }
    if (current_ && *current_ >= matches_.size()) {
        current_.reset();
    }
    searched_ = line;
    search();
}

void LargeFind::fileIsNew() {
    restart();
}

QString LargeFind::status() const {
    if (!error_.isEmpty()) {
        return error_;
    }
    if (!pattern_) {
        return {};
    }
    if (too_complex_) {
        return tr("Too complex");
    }
    const QLocale locale;
    if (matches_.empty()) {
        return running_ ? tr("Searching…") : tr("Not found");
    }
    const QString all =
        locale.toString(qulonglong{matches_.size()}) + (more_      ? QStringLiteral("+")
                                                        : running_ ? QStringLiteral("…")
                                                                   : QString());
    return current_ ? tr("%1 of %2").arg(locale.toString(qulonglong{*current_ + 1}), all) : all;
}

// ---------------------------------------------------------------- file

LargeFile::LargeFile(std::filesystem::path file, std::shared_ptr<LargeText> text, bool stream,
                     QObject* parent)
    : Viewer(parent), file_(std::move(file)), text_(std::move(text)), stream_(stream), find_(this) {
    if (stream_) {
        lock_ = use_stream_file(file_);
        live_ = text_->is_writable();
    }
    timer_.setInterval(look_interval);
    connect(&timer_, &QTimer::timeout, this, &LargeFile::look);
    stay_at_end = stream_;
    timer_.start();
    count();
}

LargeFile::~LargeFile() {
    stop_.request_stop();
    if (stream_) { // the program that writes it sees this, and ends
        ::unlink(file_.c_str());
    }
    if (lock_ >= 0) {
        ::close(lock_);
    }
}

void LargeFile::count() {
    if (counting_ || text_->counted() >= text_->size()) {
        return;
    }
    counting_ = true;
    counter_.run([self = QPointer(this), text = text_, stop = stop_.get_token()] {
        text->count(stop, [&](std::uint64_t) {
            post(self, [self] {
                self->showWantedLine();
                Q_EMIT self->changed();
            });
        });
        post(self, [self, text] {
            self->counting_ = false;
            self->count(); // it grew in the meantime
            Q_EMIT self->changed();
        });
    });
}

void LargeFile::showLineWhenCounted(std::uint64_t line) {
    wanted_line_ = line;
    showWantedLine();
}

void LargeFile::showWantedLine() {
    const auto begin = wanted_line_ > 0 ? text_->line_at(wanted_line_ - 1) : std::nullopt;
    if (begin) {
        wanted_line_ = 0;
        state = {.top = *begin, .anchor = *begin, .caret = *begin};
        Q_EMIT lineWanted(*begin);
    }
}

void LargeFile::look() {
    if (std::exchange(looking_, true)) {
        return; // a slow disk
    }
    looker_.run([self = QPointer(this), text = text_, file = file_] {
        const LargeText::Growth growth = text->look(file);
        const bool live = text->is_writable();
        std::shared_ptr<LargeText> now;
        if (growth == LargeText::Growth::New) {
            if (auto opened = LargeText::open(file)) {
                now = std::move(*opened);
            }
        }
        post(self, [self, growth, live, now] {
            self->looking_ = false;
            if (self->live_ && !live) {
                self->live_ = false;
                Q_EMIT self->changed();
            }
            if (now != nullptr) {
                self->stop_.request_stop();
                self->stop_ = {};
                self->text_ = now;
                self->counting_ = false;
                self->count();
                self->find_.fileIsNew();
                Q_EMIT self->isNew();
                Q_EMIT self->changed();
            } else if (growth == LargeText::Growth::Longer) {
                self->count();
                self->find_.fileGrew();
                Q_EMIT self->grew();
                Q_EMIT self->changed();
            }
        });
    });
}

bool LargeFile::run(CommandId command) {
    switch (command) {
    case CommandId::Copy:
    case CommandId::SelectAll:
        Q_EMIT commandWanted(command);
        return true;
    case CommandId::Find:
    case CommandId::Replace:
        find_.openBar(selected_);
        return true;
    case CommandId::UseSelectionForFind:
        if (!selected_.isEmpty()) {
            find_.setText(selected_);
        }
        return true;
    case CommandId::FindNext:
    case CommandId::FindPrevious:
        if (!find_.isOpen()) {
            find_.openBar();
        }
        command == CommandId::FindNext ? find_.next() : find_.previous();
        return true;
    case CommandId::GoToLine:
        return false; // through the command search
    default:
        return Viewer::run(command);
    }
}

Picker::LineAnswer LargeFile::goToLine(QStringView wanted) {
    const QLocale locale;
    const std::uint64_t lines = text_->line_breaks() + 1;
    const QString all = locale.toString(qulonglong{lines});
    if (wanted.isEmpty()) {
        return {.message = tr("Type one of %1 lines").arg(all)};
    }
    const qsizetype colon = wanted.indexOf(u':');
    bool valid = false;
    const qulonglong line = wanted.first(colon < 0 ? wanted.size() : colon).toULongLong(&valid);
    if (!valid || line == 0) {
        return {.message = tr("Not one of the %1 lines").arg(all), .failed = true};
    }
    const std::uint64_t shown = std::min<std::uint64_t>(line, lines);
    if (const auto begin = text_->line_at(shown - 1)) {
        find_.setOnlyMatches(false);
        Q_EMIT lineWanted(*begin);
    }
    return {.message = tr("Line %1 of %2").arg(locale.toString(qulonglong{shown}), all)};
}

QString LargeFile::nameOf(std::uint64_t bytes) {
    return QLocale().formattedDataSize(static_cast<qint64>(bytes), 1, QLocale::DataSizeSIFormat);
}

QString LargeFile::sizeText() const {
    return nameOf(text_->size());
}

QString LargeFile::linesText() const {
    const std::uint64_t size = text_->size();
    const std::uint64_t counted = text_->counted();
    // A file that grows is nearly always counted.
    if (counted + large_file_size < size) {
        return tr("Counting lines, %1 %").arg(counted * 100 / std::max<std::uint64_t>(size, 1));
    }
    const std::uint64_t breaks = text_->line_breaks();
    const bool open_end = size > 0 && text_->read(size - 1, 1) != "\n";
    const std::uint64_t lines = breaks + (open_end ? 1 : 0);
    return lines == 1 ? tr("1 line") : tr("%1 lines").arg(QLocale().toString(qulonglong{lines}));
}

double LargeFile::estimatedLines() const {
    const auto counted = static_cast<double>(text_->counted());
    const double lines = static_cast<double>(text_->line_breaks()) + 1;
    return counted > 0 ? lines * static_cast<double>(text_->size()) / counted
                       : static_cast<double>(text_->size()) / 80;
}

RemoteLog* LargeFile::log() const {
    return log_;
}

void LargeFile::setLog(RemoteLog* log) {
    log_ = log;
    Q_EMIT changed();
}

void LargeFile::showEnd() {
    stay_at_end = true;
    Q_EMIT isNew();
}

bool LargeFile::canEdit() const {
    return !live_ && log_ == nullptr && text_->size() <= largest_file_to_edit();
}

} // namespace ord
