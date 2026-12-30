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

QChar fold(QChar c) {
    const char16_t code = c.unicode();
    if (code < 128) { // most names, and much faster
        return code >= u'A' && code <= u'Z' ? QChar(static_cast<char16_t>(code + 32)) : c;
    }
    return c.toCaseFolded();
}

// Whether all letters are there in their order. It rejects most texts at once.
bool has_letters(QStringView word, const std::vector<QChar>& text) {
    qsizetype found = 0;
    for (const QChar c : text) {
        if (found < word.size() && c == word.at(found)) {
            ++found;
        }
    }
    return found == word.size();
}

struct Scratch { // kept, because one key asks for thousands of texts
    std::vector<int> score;
    std::vector<qsizetype> from;
    std::vector<QChar> folded;
    std::vector<int> own;
};

void find_starts(QStringView text, Scratch& scratch) {
    const auto width = static_cast<std::size_t>(text.size());
    scratch.own.resize(width);
    for (std::size_t j = 0; j < width; ++j) {
        const auto place = static_cast<qsizetype>(j);
        scratch.own[j] =
            letter + (starts_word(text, place) ? word_start : 0) + (place == 0 ? first_letter : 0);
    }
}

// The best way to find the letters of one word: score[i][j] is that of the first i + 1 letters
// with the last one at j. The word is folded, and the text is in the scratch. Adds the places if
// they are wanted.
std::optional<int> match_word(QStringView word, Scratch& scratch, QList<qsizetype>* places) {
    auto& [score, from, folded, own] = scratch;
    const auto letters = static_cast<std::size_t>(word.size());
    const std::size_t width = folded.size();
    score.assign(letters * width, none);
    if (places != nullptr) {
        from.assign(letters * width, -1);
    }
    for (std::size_t i = 0; i < letters; ++i) {
        const QChar wanted = word.at(static_cast<qsizetype>(i));
        int best = none; // of the letter before, not directly before this one
        qsizetype best_place = -1;
        for (std::size_t j = i; j < width; ++j) {
            if (i > 0 && j >= 2 && score[((i - 1) * width) + j - 2] > best) {
                best = score[((i - 1) * width) + j - 2];
                best_place = static_cast<qsizetype>(j) - 2;
            }
            if (folded[j] != wanted) {
                continue;
            }
            if (i == 0) {
                score[j] = own[j];
                continue;
            }
            const int directly = score[((i - 1) * width) + j - 1] + following;
            const bool follows = directly >= best;
            if (std::max(directly, best) > none / 2) {
                score[(i * width) + j] = own[j] + (follows ? directly : best);
                if (places != nullptr) {
                    from[(i * width) + j] = follows ? static_cast<qsizetype>(j) - 1 : best_place;
                }
            }
        }
    }
    const auto last = score.end() - static_cast<std::ptrdiff_t>(width);
    const auto end = std::max_element(last, score.end());
    if (*end <= none / 2) {
        return std::nullopt;
    }
    if (places != nullptr) {
        auto place = static_cast<qsizetype>(end - last);
        for (std::size_t i = letters; i-- > 0;) {
            places->append(place);
            place = from[(i * width) + static_cast<std::size_t>(place)];
        }
    }
    return *end;
}

} // namespace

FuzzyQuery::FuzzyQuery(QStringView query) {
    for (const QStringView word : query.split(u' ', Qt::SkipEmptyParts)) {
        QString folded = word.first(std::min(word.size(), longest_word)).toString();
        std::ranges::transform(folded, folded.begin(), fold);
        words_.append(std::move(folded));
    }
}

std::optional<int> FuzzyQuery::find(QStringView text, QList<qsizetype>* places) const {
    text = text.first(std::min(text.size(), longest_text));
    thread_local Scratch scratch;
    scratch.folded.resize(static_cast<std::size_t>(text.size()));
    std::ranges::transform(text, scratch.folded.begin(), fold);
    if (!std::ranges::all_of(
            words_, [&](const QString& word) { return has_letters(word, scratch.folded); })) {
        return std::nullopt;
    }
    find_starts(text, scratch);
    int score = 0;
    for (const QString& word : words_) {
        const auto found = match_word(word, scratch, places);
        if (!found) {
            return std::nullopt;
        }
        score += *found;
    }
    // A shorter text fits better.
    return words_.isEmpty() ? 0 : score - static_cast<int>(text.size() / 8);
}

std::optional<int> FuzzyQuery::score(QStringView text) const {
    return find(text, nullptr);
}

std::optional<FuzzyMatch> FuzzyQuery::match(QStringView text) const {
    FuzzyMatch all;
    const auto score = find(text, &all.places);
    if (!score) {
        return std::nullopt;
    }
    all.score = *score;
    std::ranges::sort(all.places);
    all.places.erase(std::ranges::unique(all.places).begin(), all.places.end());
    return all;
}

std::optional<FuzzyMatch> fuzzy_match(QStringView query, QStringView text) {
    return FuzzyQuery(query).match(text);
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
