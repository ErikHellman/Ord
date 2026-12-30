// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
// Format Document
#include "document.h"

#include "core/format/format.h"
#include "core/remote_path.h"

#include <QCoreApplication>
#include <QPointer>

#include <algorithm>
#include <tuple>

namespace ord {
namespace {

constexpr std::string_view space = " \t\r\n";

// The characters that a formatter does not add or take away
bool stays(char c) {
    return !std::string_view(" \t\r\n,'\"").contains(c);
}

// Where the letter at `offset` of the old text is in the new one.
std::size_t same_letter(std::string_view old, std::string_view now, std::size_t offset) {
    offset = std::min(offset, old.size());
    auto before = std::ranges::count_if(old.substr(0, offset), stays);
    const bool behind = offset > 0 && stays(old[offset - 1]);
    if (!behind) {
        ++before; // in front of the next letter
    }
    for (std::size_t i = 0; i < now.size(); ++i) {
        if (stays(now[i]) && --before == 0) {
            return behind ? i + 1 : i;
        }
    }
    return behind && before == 0 ? 0 : now.size();
}

} // namespace

struct Document::FormatJob {
    Text text;
    std::size_t begin = 0;
    std::size_t end = 0;
    const Language* language = nullptr;
    std::filesystem::path file; // whose folder has the rules
    std::optional<Indentation> chosen;
    std::optional<Indentation> detected;
    bool part = false;
    std::string base;
    Selections selections;

    FormatRules rules;
    std::string old;
    Formatted result;
};

void Document::formatText(const Selections& selections, Selection selection,
                          const std::filesystem::path& folder) {
    if (!loaded_ || formatting_) {
        return;
    }
    auto job = std::make_shared<FormatJob>();
    job->text = text();
    job->language = language_;
    job->file = file_.empty() && !folder.empty() ? folder / "untitled" : file_;
    if (is_remote(job->file)) { // Its rules are not here.
        job->file = "/" / job->file.filename();
    }
    job->chosen = chosen_indentation_;
    job->detected = detected_indentation_;
    job->selections = selections;
    job->end = text().size();
    if (selection.caret != selection.anchor) {
        job->part = true;
        job->begin = std::min(selection.caret, selection.anchor);
        job->end = std::max(selection.caret, selection.anchor);
    }
    if (is_json_lines(file_)) {
        setProblem(tr("Ord does not format JSON Lines, where each line is a value"), {});
        return;
    }
    formatting_ = true;
    formatter_ = std::jthread([this, job] {
        runFormat(*job);
        QMetaObject::invokeMethod(
            QCoreApplication::instance(),
            [self = QPointer<Document>(this), job] {
                if (self) {
                    self->useFormat(*job);
                }
            },
            Qt::QueuedConnection);
    });
}

// On a thread of its own
void Document::runFormat(FormatJob& job) {
    if (job.end - job.begin > largest_format) {
        job.result = format_text(*job.language, std::string(largest_format + 1, ' '), {});
        return;
    }
    if (job.part) {
        // From the first letter to the last one, with the indentation of the first line
        const std::size_t line = job.text.line_start(job.text.line_of(job.begin));
        std::string selected = job.text.substr(job.begin, job.end - job.begin);
        const std::size_t first = std::min(selected.find_first_not_of(space), selected.size());
        job.begin += first;
        selected.erase(0, first);
        selected.resize(selected.find_last_not_of(space) + 1);
        job.end = job.begin + selected.size();
        const std::size_t own = job.text.line_start(job.text.line_of(job.begin));
        const std::string before =
            job.text.substr(std::max(line, own), job.begin - std::max(line, own));
        job.base = before.substr(0, std::min(before.find_first_not_of(" \t"), before.size()));
        job.old = std::move(selected);
    } else {
        job.old = job.text.str();
    }
    if (job.language == &plain_text()) {
        const Language* const found = language_to_format(job.old);
        job.language = found != nullptr ? found : job.language;
    }
    job.rules = read_format_rules(job.file, read_editorconfig(job.file), job.chosen, job.detected);
    job.rules.part = job.part;
    job.rules.base = job.base;
    const bool with_base = job.part && job.language->id == "yaml";
    job.result = format_text(*job.language, with_base ? job.base + job.old : job.old, job.rules);
    if (!job.result) {
        std::optional<std::size_t>& offset = job.result.error().offset;
        offset = offset.transform([&](std::size_t at) {
            return job.begin + (with_base ? at - std::min(at, job.base.size()) : at);
        });
    }
}

void Document::useFormat(const FormatJob& job) {
    formatting_ = false;
    if (!text().same_as(job.text)) {
        return; // the user typed in the meantime
    }
    if (!job.result) {
        const QString message = QCoreApplication::translate("Format", job.result.error().message);
        setProblem(message, job.result.error().offset);
        return;
    }
    setProblem({}, {});
    if (job.language != language_ && !job.part) {
        setLanguage(*job.language);
    }
    const std::string& now = *job.result;
    const std::string& old = job.old;
    if (now != old) {
        // Only the lines that change, so that the marks of the others stay.
        const auto [a, b] = std::ranges::mismatch(old, now);
        std::size_t prefix = static_cast<std::size_t>(a - old.begin());
        prefix = prefix == 0 ? 0 : old.rfind('\n', prefix - 1) + 1; // 0 if there is none
        std::size_t suffix = 0;
        const std::size_t most = std::min(old.size(), now.size()) - prefix;
        while (suffix < most && old[old.size() - 1 - suffix] == now[now.size() - 1 - suffix]) {
            ++suffix;
        }
        while (suffix > 0 && old[old.size() - suffix] != '\n') {
            --suffix;
        }
        Selections after;
        for (const Selection& selection : job.selections) {
            const auto place = [&](std::size_t offset) {
                if (offset < job.begin) {
                    return offset;
                }
                if (offset > job.end) {
                    return offset - old.size() + now.size();
                }
                return job.begin + same_letter(old, now, offset - job.begin);
            };
            after.push_back({.anchor = place(selection.anchor), .caret = place(selection.caret)});
        }
        const Edit change{.offset = job.begin + prefix,
                          .removed = old.size() - prefix - suffix,
                          .inserted =
                              std::string_view(now).substr(prefix, now.size() - prefix - suffix)};
        sealUndoStep();
        edit(std::span(&change, 1), job.selections);
        setSelectionsAfter(after);
        sealUndoStep();
        Q_EMIT selectionsRestored(after);
        Q_EMIT formatted();
    }
    if (job.rules.line_ending && !job.part && *job.rules.line_ending != format_.line_ending) {
        TextFormat changed = format_;
        changed.line_ending = *job.rules.line_ending;
        setFormat(changed);
    }
}

void Document::setProblem(const QString& message, std::optional<std::size_t> offset) {
    const std::size_t line = offset ? text().line_of(*offset) : 0;
    const int problem_line = offset ? static_cast<int>(line) + 1 : 0;
    int column = 0;
    if (offset) {
        const std::string before =
            text().substr(text().line_start(line), *offset - text().line_start(line));
        column = 1 + static_cast<int>(std::ranges::count_if(before, [](char c) {
                     return (static_cast<unsigned char>(c) & 0xC0U) != 0x80U;
                 }));
    }
    if (std::tie(problem_, problem_line_, problem_column_) !=
        std::tie(message, problem_line, column)) {
        problem_ = message;
        problem_line_ = problem_line;
        problem_column_ = column;
        Q_EMIT problemChanged();
    }
}

} // namespace ord
