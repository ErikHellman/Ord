// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace ord {

struct FuzzyMatch {
    int score = 0;
    QList<qsizetype> places; // of the characters that match, ascending
};

// All words of the query must be in the text, with their letters in this order. Letters that
// follow each other, and starts of words, count more. An empty query matches everything.
class FuzzyQuery {
public:
    explicit FuzzyQuery(QStringView query);

    std::optional<int> score(QStringView text) const; // without the places, which is faster
    std::optional<FuzzyMatch> match(QStringView text) const;

private:
    std::optional<int> find(QStringView text, QList<qsizetype>* places) const;

    QStringList words_; // folded
};

// The same for one text.
std::optional<FuzzyMatch> fuzzy_match(QStringView query, QStringView text);

// The text as HTML, with the places in bold.
QString marked_html(QStringView text, const QList<qsizetype>& places);

} // namespace ord
