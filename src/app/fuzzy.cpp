// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "fuzzy.h"

#include <algorithm>
#include <limits>
#include <vector>

namespace ord {
namespace {

constexpr qsizetype longest_text = 400;
constexpr qsizetype longest_word = 60;
constexpr int none = std::numeric_limits<int>::min() / 2;
constexpr int letter = 10;
constexpr int following = 14;
constexpr int word_start = 12;
constexpr int first_letter = 8;

bool starts_word(QStringView text, qsizetype at) {
    if (at == 0) {
        return true;
    }
    const QChar before = text.at(at - 1);
    const QChar here = text.at(at);
    return (!before.isLetterOrNumber() && here.isLetterOrNumber()) ||
           (before.isLower() && here.isUpper());
}

// The best way to find the letters of one word: score[i][j] is that of the first i + 1 letters
// with the last one at j.
std::optional<FuzzyMatch> match_word(QStringView word, QStringView text) {
    const auto letters = static_cast<std::size_t>(word.size());
    const auto width = static_cast<std::size_t>(text.size());
    if (letters > width) {
        return std::nullopt;
    }
    std::vector<int> score(letters * width, none);
    std::vector<qsizetype> from(letters * width, -1);
    for (std::size_t i = 0; i < letters; ++i) {
        const QChar wanted = word.at(static_cast<qsizetype>(i)).toCaseFolded();
        int best = none; // of the letter before, not directly before this one
        qsizetype best_place = -1;
        for (std::size_t j = i; j < width; ++j) {
            if (i > 0 && j >= 2 && score[((i - 1) * width) + j - 2] > best) {
                best = score[((i - 1) * width) + j - 2];
                best_place = static_cast<qsizetype>(j) - 2;
            }
            const auto place = static_cast<qsizetype>(j);
            if (text.at(place).toCaseFolded() != wanted) {
                continue;
            }
            const int own = letter + (starts_word(text, place) ? word_start : 0) +
                            (place == 0 ? first_letter : 0);
            if (i == 0) {
                score[j] = own;
                continue;
            }
            const int directly = j > 0 ? score[((i - 1) * width) + j - 1] + following : none;
            const bool follows = directly >= best;
            if (std::max(directly, best) > none / 2) {
                score[(i * width) + j] = own + (follows ? directly : best);
                from[(i * width) + j] = follows ? place - 1 : best_place;
            }
        }
    }
    const auto last = score.end() - static_cast<std::ptrdiff_t>(width);
    const auto end = std::max_element(last, score.end());
    if (*end <= none / 2) {
        return std::nullopt;
    }
    FuzzyMatch match{.score = *end, .places = {}};
    auto place = static_cast<qsizetype>(end - last);
    for (std::size_t i = letters; i-- > 0;) {
        match.places.prepend(place);
        place = from[(i * width) + static_cast<std::size_t>(place)];
    }
    return match;
}

} // namespace

std::optional<FuzzyMatch> fuzzy_match(QStringView query, QStringView text) {
    text = text.first(std::min(text.size(), longest_text));
    FuzzyMatch all;
    for (const QStringView word : query.split(u' ', Qt::SkipEmptyParts)) {
        const auto match = match_word(word.first(std::min(word.size(), longest_word)), text);
        if (!match) {
            return std::nullopt;
        }
        all.score += match->score;
        all.places += match->places;
    }
    std::ranges::sort(all.places);
    all.places.erase(std::ranges::unique(all.places).begin(), all.places.end());
    if (!all.places.isEmpty()) {
        all.score -= static_cast<int>(text.size() / 8); // a shorter text fits better
    }
    return all;
}

QString marked_html(QStringView text, const QList<qsizetype>& places) {
    QString html;
    qsizetype done = 0;
    for (qsizetype i = 0; i < places.size();) {
        const qsizetype begin = places.at(i);
        qsizetype end = begin + 1;
        ++i;
        while (i < places.size() && places.at(i) == end) {
            ++i;
            ++end;
        }
        html += text.sliced(done, begin - done).toString().toHtmlEscaped() + u"<b>" +
                text.sliced(begin, end - begin).toString().toHtmlEscaped() + u"</b>";
        done = end;
    }
    return html + text.sliced(done).toString().toHtmlEscaped();
}

} // namespace ord
