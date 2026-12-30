// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "highlighter.h"

#include "core/lexer.h"
#include "startup_trace.h"

#include <QCoreApplication>
#include <QPointer>

#include <algorithm>

namespace ord {
namespace {

// Text that gets its colors before it is visible, on each side
constexpr std::size_t margin = std::size_t{24} * 1024;
// The first parse of a larger text takes long enough that simple colors come first.
constexpr std::size_t slow_text = 500'000;

} // namespace

struct Highlighter::Job {
    std::uint64_t generation = 0;
    const Language* language = nullptr;
    Text text;
    std::optional<SyntaxTree> tree; // of the text before `change`
    std::optional<Change> change;
    std::vector<std::pair<const void*, Range>> ranges;
    bool simple = false; // only the quick colors, before the first parse
};

struct Highlighter::Result {
    std::uint64_t generation = 0;
    std::optional<SyntaxTree> tree;
    std::vector<std::pair<const void*, Part>> parts;
    bool simple = false;
};

Highlighter::Highlighter(QObject* parent) : QObject(parent) {}

Highlighter::~Highlighter() {
    stop_.request_stop();
}

void Highlighter::setText(const Text& text, const Language& language) {
    stop_.request_stop();
    stop_ = {};
    ++generation_;
    text_ = text;
    language_ = &language;
    tree_.reset();
    since_tree_.reset();
    since_job_.reset();
    for (auto& [view, part] : parts_) {
        part = {.shown = {.begin = std::min(part.shown.begin, text.size()),
                          .end = std::min(part.shown.end, text.size())}};
    }
    busy_ = false;
    stale_ = true;
    Q_EMIT colored();
    update();
}

void Highlighter::edited(const Text& now, const Change& change) {
    text_ = now;
    const auto add = [&change](std::optional<Change>& all) {
        all = all ? merged(*all, change) : change;
    };
    if (tree_) {
        add(since_tree_);
    }
    if (busy_) {
        add(since_job_);
    }
    for (auto& [view, part] : parts_) {
        move_spans(part.spans, change);
        for (Range* range : {&part.shown, &part.known}) {
            range->begin =
                range->begin <= change.offset ? range->begin : moved(range->begin, change);
            range->end = moved(range->end, change);
        }
    }
    stale_ = true;
    update();
}

void Highlighter::show(const void* view, std::size_t begin, std::size_t end) {
    parts_[view].shown = {.begin = begin, .end = end};
    update();
}

SyntaxSpans Highlighter::spans(const void* view, std::size_t begin, std::size_t end) const {
    const auto part = parts_.find(view);
    if (part == parts_.end()) {
        return {};
    }
    SyntaxSpans found;
    const SyntaxSpans& all = part->second.spans;
    for (auto span = std::ranges::upper_bound(all, begin, {}, &SyntaxSpan::end);
         span != all.end() && span->begin < end; ++span) {
        found.push_back({.begin = std::max(span->begin, begin),
                         .end = std::min(span->end, end),
                         .kind = span->kind});
    }
    return found;
}

void Highlighter::update() {
    if (busy_ || parts_.empty() || !has_colors(*language_)) {
        return;
    }
    const auto needs_colors = [this](const auto& entry) {
        const auto& [shown, known, spans] = entry.second;
        const std::size_t before = std::min(margin / 2, shown.begin);
        const std::size_t after = std::min(margin / 2, text_.size() - shown.end);
        return shown.begin < known.begin + (known.begin > 0 ? before : 0) ||
               shown.end + (known.end < text_.size() ? after : 0) > known.end;
    };
    if (!stale_ && std::ranges::none_of(parts_, needs_colors)) {
        return;
    }
    Job job{.generation = generation_,
            .language = language_,
            .text = text_,
            .tree = tree_,
            .change = since_tree_};
    for (const auto& [view, part] : parts_) {
        const std::size_t begin = part.shown.begin - std::min(margin, part.shown.begin);
        const std::size_t end = std::min(part.shown.end + margin, text_.size());
        job.ranges.push_back({view, {.begin = begin, .end = end}});
    }
    job.simple = !tree_ && text_.size() > slow_text;
    busy_ = true;
    stale_ = false;
    since_job_.reset();
    const auto post = [self = QPointer(this)](Result result) {
        QMetaObject::invokeMethod(
            QCoreApplication::instance(),
            [self, result = std::make_shared<Result>(std::move(result))] {
                if (self != nullptr) {
                    self->apply(*result);
                }
            },
            Qt::QueuedConnection);
    };
    worker_.run([job = std::move(job), post, stop = stop_.get_token()] mutable {
        if (job.simple) {
            post(work(job, stop));
            job.simple = false;
        }
        if (!stop.stop_requested()) {
            post(work(job, stop));
        }
    });
}

Highlighter::Result Highlighter::work(const Job& job, const std::stop_token& stop) {
    Result result{.generation = job.generation, .simple = job.simple};
    if (!job.simple && job.text.size() <= SyntaxTree::largest_in(job.language->id)) {
        if (job.tree && !job.change) {
            result.tree = job.tree;
        } else if (job.tree) {
            result.tree = job.tree->edited(job.text, *job.change, stop);
        } else {
            result.tree = SyntaxTree::parse(Grammar::of(*job.language), job.text, stop);
        }
    }
    for (const auto& [view, range] : job.ranges) {
        SyntaxSpans spans = result.tree
                                ? result.tree->spans(range.begin, range.end)
                                : simple_spans(*job.language, job.text, range.begin, range.end);
        result.parts.push_back({view, {.shown = range, .known = range, .spans = std::move(spans)}});
    }
    trace::mark("colors_ready");
    return result;
}

void Highlighter::apply(Result& result) {
    if (result.generation != generation_) {
        return;
    }
    if (!result.simple) {
        busy_ = false;
        tree_ = std::move(result.tree);
        since_tree_ = tree_ ? since_job_ : std::nullopt;
    }
    for (auto& [view, part] : result.parts) {
        const auto mine = parts_.find(view);
        if (mine == parts_.end()) {
            continue;
        }
        if (since_job_) {
            move_spans(part.spans, *since_job_);
            part.known.begin = part.known.begin <= since_job_->offset
                                   ? part.known.begin
                                   : moved(part.known.begin, *since_job_);
            part.known.end = moved(part.known.end, *since_job_);
        }
        mine->second.known = part.known;
        mine->second.spans = std::move(part.spans);
    }
    Q_EMIT colored();
    update();
}

} // namespace ord
