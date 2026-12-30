// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "spoken.h"

namespace ord {

namespace {

QAccessibleInterface* make_spoken(const QString& name, QObject* object) {
    // The class itself comes before its base, so this is the first call for these views.
    if (name.startsWith(QLatin1String("ord::"))) {
        auto* item = qobject_cast<QQuickItem*>(object);
        const auto* spoken = dynamic_cast<const Spoken*>(object);
        if (item != nullptr && spoken != nullptr) {
            return new SpokenAccessible(item, spoken); // Qt owns it
        }
    }
    return nullptr;
}

} // namespace

void SpokenAccessible::install() {
    QAccessible::installFactory(make_spoken);
}

QAccessible::State SpokenAccessible::state() const {
    QAccessible::State state = QAccessibleQuickItem::state();
    state.focusable = true;
    state.focused = item()->hasActiveFocus();
    state.readOnly = true;
    state.multiLine = true;
    return state;
}

void* SpokenAccessible::interface_cast(QAccessible::InterfaceType type) {
    if (type == QAccessible::TextInterface) {
        return static_cast<QAccessibleTextInterface*>(this);
    }
    return QAccessibleQuickItem::interface_cast(type);
}

QString SpokenAccessible::text(int start, int end) const {
    const QString all = spoken_->spokenText();
    const qsizetype from = std::clamp<qsizetype>(start, 0, all.size());
    const qsizetype to = end < 0 ? all.size() : std::clamp<qsizetype>(end, from, all.size());
    return all.sliced(from, to - from);
}

} // namespace ord
