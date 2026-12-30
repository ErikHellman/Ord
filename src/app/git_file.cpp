// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "git_file.h"

#include "count_use.h"
#include "document.h"
#include "git_runner.h"
#include "repository.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QLocale>

#include <algorithm>

namespace ord {

using namespace Qt::StringLiterals;

namespace {

constexpr int first_wait_ms = 150; // so that the window comes first
constexpr int typing_pause_ms = 700;
constexpr std::size_t largest_text = std::size_t{20} * 1024 * 1024;

} // namespace

GitFile::GitFile(Document* document, Git& git) : QObject(document), document_(document), git_(git) {
    connect(document, &Document::fileChanged, this, &GitFile::fileChanged);
    connect(document, &Document::loadedChanged, this, &GitFile::refresh);
    connect(document, &Document::edited, this, &GitFile::edited);
    connect(document, &Document::saved, this, [this] {
        if (repository_ != nullptr) {
            repository_->refresh();
        }
    });
    typing_.setSingleShot(true);
    typing_.setInterval(typing_pause_ms);
    connect(&typing_, &QTimer::timeout, this, &GitFile::readBlame);
    QTimer::singleShot(first_wait_ms, this, [this] {
        if (!started_) {
            fileChanged();
        }
    });
}

GitFile::~GitFile() {
    stop_.request_stop();
}

template <typename Then>
void GitFile::ask(std::vector<std::string> arguments, std::string input, const Then& then) {
    git_.runner().run([self = QPointer(this), stop = stop_.get_token(), then,
                       run = GitRun{.folder = document_->file().parent_path(),
                                    .arguments = std::move(arguments),
                                    .input = std::move(input)}] {
        if (stop.stop_requested()) {
            return;
        }
        auto output = std::make_shared<std::optional<std::string>>(run_git(run, stop));
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, stop, then, output] {
            if (self != nullptr && !stop.stop_requested()) {
                then(*output);
            }
        });
    });
}

void GitFile::fileChanged() {
    started_ = true;
    stop_.request_stop();
    stop_ = {};
    base_.reset();
    changes_.clear();
    blame_ = {};
    messages_.clear(); // one that was on its way does not come
    std::shared_ptr<Repository> now =
        document_->file().empty() ? nullptr : git_.repositoryOf(document_->file());
    if (now != repository_) {
        if (repository_ != nullptr) {
            repository_->disconnect(this);
        }
        repository_ = std::move(now);
        if (repository_ != nullptr) {
            // A commit or a checkout
            connect(repository_.get(), &Repository::changed, this, &GitFile::refresh);
        }
        Q_EMIT repositoryChanged();
    }
    Q_EMIT changesChanged();
    Q_EMIT blameChanged();
    refresh();
}

void GitFile::refresh() {
    if (repository_ == nullptr || !document_->loaded() || document_->viewer() != nullptr ||
        document_->text().size() > largest_text) {
        return;
    }
    ask({"cat-file", "blob", "HEAD:./" + document_->file().filename().string()}, {},
        [this](const std::optional<std::string>& content) {
            if (content && content->size() <= largest_text) {
                const std::shared_ptr<char> copy(new char[content->size()],
                                                 std::default_delete<char[]>());
                std::ranges::copy(*content, copy.get());
                Text base = decode_text(copy, content->size()).text;
                if (base_ && base_->str() == base.str()) {
                    return; // revert() has to wait for no comparison
                }
                base_ = std::move(base);
            } else {
                base_.reset();
            }
            compare();
        });
    readBlame();
}

// ---------------------------------------------------------------- changes

void GitFile::edited(const Text& old, const Change& change) {
    if (repository_ == nullptr) {
        return;
    }
    const std::size_t line = old.line_of(change.offset);
    const auto added = static_cast<std::ptrdiff_t>(document_->text().line_count()) -
                       static_cast<std::ptrdiff_t>(old.line_count());
    move_changes(changes_, line, added);
    if (blamed()) {
        // The new lines have no commit yet.
        const std::size_t old_end = old.line_of(change.offset + change.removed) + 1;
        const std::size_t end = document_->text().line_of(change.offset + change.inserted) + 1;
        std::vector<std::uint32_t>& lines = blame_.lines;
        const auto at = [&lines](std::size_t place) {
            return lines.begin() + static_cast<std::ptrdiff_t>(std::min(place, lines.size()));
        };
        lines.erase(at(line), at(old_end));
        lines.insert(at(line), end - line, GitBlame::none);
        typing_.start();
        Q_EMIT blameChanged();
    }
    compare();
}

void GitFile::compare() {
    if (!base_) {
        if (!changes_.empty()) {
            changes_.clear();
        }
        Q_EMIT changesChanged();
        return;
    }
    if (std::exchange(comparing_, true)) {
        compare_again_ = true;
        return;
    }
    git_.differ().run([self = QPointer(this), base = *base_, text = document_->text()] {
        auto changes = diff_lines(base, text);
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, base, text,
                                                                 changes = std::move(changes)] {
            if (self == nullptr) {
                return;
            }
            self->comparing_ = false;
            const bool current =
                self->base_ && base.same_as(*self->base_) && text.same_as(self->document_->text());
            if (std::exchange(self->compare_again_, false) || !current) {
                self->compare();
                return;
            }
            self->changes_ = changes;
            Q_EMIT self->changesChanged();
        });
    });
}

int GitFile::changeAt(std::size_t line) const {
    const auto found = std::ranges::find_if(changes_, [line](const LineChange& change) {
        return change.begin == change.end ? line == change.begin || line + 1 == change.begin
                                          : line >= change.begin && line < change.end;
    });
    return found != changes_.end() ? static_cast<int>(found - changes_.begin()) : -1;
}

int GitFile::nextChange(std::size_t line, bool forward) const {
    if (changes_.empty()) {
        return -1;
    }
    if (forward) {
        const auto after = std::ranges::upper_bound(changes_, line, {}, &LineChange::begin);
        return after != changes_.end() ? static_cast<int>(after - changes_.begin()) : 0;
    }
    const auto before = std::ranges::lower_bound(changes_, line, {}, &LineChange::begin);
    return before != changes_.begin() ? static_cast<int>(before - changes_.begin()) - 1
                                      : count() - 1;
}

namespace {

// The lines with their line breaks
Selection range_of(const Text& text, std::size_t begin, std::size_t end) {
    const auto start = [&text](std::size_t line) {
        return line < text.line_count() ? text.line_start(line) : text.size();
    };
    return {.anchor = start(begin), .caret = start(end)};
}

} // namespace

QString GitFile::before(int change) const {
    if (change < 0 || change >= count() || !base_) {
        return {};
    }
    constexpr std::size_t most_shown = 100'000;
    const LineChange& entry = changes_[static_cast<std::size_t>(change)];
    const Selection range = range_of(*base_, entry.old_begin, entry.old_end);
    QString text = QString::fromStdString(
        base_->substr(range.begin(), std::min(range.end() - range.begin(), most_shown)));
    text.remove(u'\r');
    if (text.endsWith(u'\n')) {
        text.chop(1);
    }
    return text;
}

int GitFile::kindOf(int change) const {
    return change >= 0 && change < count()
               ? static_cast<int>(changes_[static_cast<std::size_t>(change)].kind())
               : 0;
}

int GitFile::firstLine(int change) const {
    return change >= 0 && change < count()
               ? static_cast<int>(changes_[static_cast<std::size_t>(change)].begin)
               : 0;
}

int GitFile::lastLine(int change) const {
    return change >= 0 && change < count()
               ? static_cast<int>(changes_[static_cast<std::size_t>(change)].end)
               : 0;
}

void GitFile::revert(int change) {
    if (change < 0 || change >= count() || !base_ || comparing_) {
        return;
    }
    const LineChange entry = changes_[static_cast<std::size_t>(change)];
    count_use("git_change_revert", {{"kind", entry.begin == entry.end           ? "deleted"
                                             : entry.old_begin == entry.old_end ? "added"
                                                                                : "changed"}});
    const Text& text = document_->text();
    const Selection old = range_of(*base_, entry.old_begin, entry.old_end);
    const Selection now = range_of(text, entry.begin, entry.end);
    std::string lines = base_->substr(old.begin(), old.end() - old.begin());
    // The line breaks are those of the document.
    std::erase(lines, '\r');
    if (!lines.empty() && !lines.ends_with('\n') && now.end() < text.size()) {
        lines += '\n';
    }
    if (!lines.empty() && now.begin() == text.size() && !text.empty() &&
        text.substr(text.size() - 1, 1) != "\n") {
        lines.insert(0, "\n");
    }
    const Edit edit{.offset = now.begin(), .removed = now.end() - now.begin(), .inserted = lines};
    document_->sealUndoStep();
    document_->edit({&edit, 1}, {{.anchor = now.begin(), .caret = now.begin()}});
    document_->sealUndoStep();
}

// ---------------------------------------------------------------- blame

void GitFile::setBlameShown(bool shown) {
    if (shown != blame_shown_) {
        blame_shown_ = shown;
        if (shown) {
            readBlame();
        } else {
            blame_ = {};
        }
        Q_EMIT blameChanged();
    }
}

void GitFile::readBlame() {
    if (!blame_shown_ || repository_ == nullptr || !document_->loaded() ||
        document_->text().size() > largest_text) {
        return;
    }
    const std::string name = document_->file().filename().string();
    // Git gets the text as it is in the window. Without textconv it starts no other program.
    ask({"blame", "--porcelain", "--no-textconv", "--contents", "-", "--", name},
        document_->text().str(),
        [this, text = document_->text()](const std::optional<std::string>& output) {
            if (output && text.same_as(document_->text())) {
                blame_ = parse_git_blame(*output);
                Q_EMIT blameChanged();
            }
        });
}

const GitBlame::Commit* GitFile::commitOf(std::size_t line) const {
    const std::uint32_t index = blame_.commitOfLine(line);
    if (index == GitBlame::none) {
        return nullptr;
    }
    const GitBlame::Commit& commit = blame_.commits[index];
    return commit.committed() ? &commit : nullptr;
}

QVariantMap GitFile::commitAt(int line) {
    const GitBlame::Commit* commit = line >= 0 ? commitOf(static_cast<std::size_t>(line)) : nullptr;
    if (commit == nullptr) {
        return {{u"author"_s, tr("Not committed yet")},
                {u"mail"_s, QString()},
                {u"date"_s, QString()},
                {u"hash"_s, QString()},
                {u"message"_s, QString()}};
    }
    const auto known = messages_.find(commit->hash);
    if (known == messages_.end()) {
        messages_[commit->hash] = QString::fromStdString(commit->summary);
        ask({"show", "-s", "--no-show-signature", "--format=%B", commit->hash}, {},
            [this, hash = commit->hash](const std::optional<std::string>& message) {
                if (message) {
                    messages_[hash] = QString::fromStdString(*message).trimmed();
                    Q_EMIT messageRead();
                }
            });
    }
    const QDateTime date = QDateTime::fromSecsSinceEpoch(commit->time);
    return {{u"author"_s, QString::fromStdString(commit->author)},
            {u"mail"_s, QString::fromStdString(commit->mail)},
            {u"date"_s, QLocale().toString(date, QLocale::ShortFormat)},
            {u"hash"_s, QString::fromStdString(commit->hash.substr(0, 8))},
            {u"message"_s, messages_[commit->hash]}};
}

} // namespace ord
