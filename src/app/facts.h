// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <QString>
#include <QVariantMap>

#include <utility>

namespace ord {

// Names with values for a FactsTable. A name without a value begins a new section.
class Facts {
public:
    void section(const QString& title) { waiting_ = title; }
    // Nothing without a value
    void add(const QString& name, const QString& value) {
        if (value.isEmpty()) {
            return;
        }
        if (!waiting_.isEmpty()) {
            all_ += QVariantMap{{QStringLiteral("section"), std::exchange(waiting_, {})}};
        }
        all_ += QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("value"), value}};
    }
    QVariantList take() { return std::move(all_); }

private:
    QVariantList all_;
    QString waiting_;
};

} // namespace ord
