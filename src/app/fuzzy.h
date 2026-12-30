// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <QList>
#include <QString>

#include <optional>

namespace ord {

struct FuzzyMatch {
    int score = 0;
    QList<qsizetype> places; // of the characters that match, ascending
};

// All words of the query must be in the text, with their letters in this order. Letters that
// follow each other, and starts of words, count more. An empty query matches everything.
std::optional<FuzzyMatch> fuzzy_match(QStringView query, QStringView text);

// The text as HTML, with the places in bold.
QString marked_html(QStringView text, const QList<qsizetype>& places);

} // namespace ord
