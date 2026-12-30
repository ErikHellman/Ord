// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/syntax.h"
#include "worker.h"

#include <QObject>

#include <map>
#include <optional>

namespace ord {

// The syntax colors of one document. A thread parses the text, one time after another, and finds
// the colors of what the views show and of some text around it. Until a new result is there, the
// colors of the last one move with the text.
class Highlighter : public QObject {
    Q_OBJECT

public:
    explicit Highlighter(QObject* parent = nullptr);
    ~Highlighter() override;

    // A new text, or another language for it.
    void setText(const Text& text, const Language& language);
    void edited(const Text& now, const Change& change);

    // The part that a view shows now.
    void show(const void* view, std::size_t begin, std::size_t end);
    void forget(const void* view) { parts_.erase(view); }
    // What is known for this view
    SyntaxSpans spans(const void* view, std::size_t begin, std::size_t end) const;
    // Nothing waits for the thread.
    bool idle() const { return !busy_; }

Q_SIGNALS:
    void colored();

private:
    struct Range {
        std::size_t begin = 0;
        std::size_t end = 0;
    };
    struct Part {
        Range shown;
        Range known;
        SyntaxSpans spans;
    };
    struct Job;
    struct Result;

    static Result work(const Job& job, const std::stop_token& stop);
    void update();
    void apply(Result& result);

    const Language* language_ = &plain_text();
    Text text_;
    std::map<const void*, Part> parts_;
    std::optional<SyntaxTree> tree_;
    std::optional<Change> since_tree_;
    std::optional<Change> since_job_;
    std::uint64_t generation_ = 0;
    bool stale_ = false; // the text is not the one of the last result
    bool busy_ = false;
    std::stop_source stop_;
    Worker worker_;
};

} // namespace ord
