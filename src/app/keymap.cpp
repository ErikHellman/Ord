// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "keymap.h"

#include <QKeySequence>

#include <algorithm>
#include <array>

namespace ord {
namespace {

// Keys of the number pad are the same as the others.
int without_pad(QKeyCombination key) {
    return QKeyCombination(key.keyboardModifiers() & ~Qt::KeypadModifier, key.key()).toCombined();
}

bool is_function_key(Qt::Key key) {
    return key >= Qt::Key_F1 && key <= Qt::Key_F35;
}

} // namespace

QList<int> Keymap::keys(const Command& command) const {
    if (const auto found = changes_.find(command.id); found != changes_.end()) {
        return *found;
    }
    QList<int> keys;
    for (const int key : command.keys) {
        if (std::ranges::none_of(changes_,
                                 [key](const QList<int>& taken) { return taken.contains(key); })) {
            keys.append(key);
        }
    }
    return keys;
}

const Command* Keymap::command(QKeyCombination key) const {
    const int wanted = without_pad(key);
    // The choice of the user comes before the usual keys.
    for (const bool changed : {true, false}) {
        for (const Command& command : commands()) {
            if (isChanged(command) != changed) {
                continue;
            }
            if (changed ? changes_[command.id].contains(wanted)
                        : std::ranges::contains(command.keys, wanted)) {
                return &command;
            }
        }
    }
    return nullptr;
}

void Keymap::set(const Command& command, const QList<int>& keys) {
    for (auto change = changes_.begin(); change != changes_.end(); ++change) {
        if (change.key() != command.id) {
            change->removeIf([&keys](int key) { return keys.contains(key); });
        }
    }
    if (std::ranges::equal(keys, command.keys)) {
        restore(command);
    } else {
        changes_[command.id] = keys;
    }
}

QString Keymap::toText(const QList<int>& keys) {
    QStringList all;
    for (const int key : keys) {
        all.append(QKeySequence(key).toString(QKeySequence::PortableText));
    }
    return all.join(u"; ");
}

QList<int> Keymap::fromText(const QString& text) {
    QList<int> keys;
    for (const QString& part : text.split(QStringView(u"; ").toString(), Qt::SkipEmptyParts)) {
        const QKeySequence sequence = QKeySequence::fromString(part, QKeySequence::PortableText);
        if (sequence.count() == 1 && sequence[0].key() != Qt::Key_unknown &&
            problem_of(sequence[0].toCombined()) == KeyProblem::None) {
            keys.append(sequence[0].toCombined());
        }
    }
    return keys;
}

KeyProblem problem_of(int combined) {
    const auto key =
        QKeyCombination::fromCombined(without_pad(QKeyCombination::fromCombined(combined)));
    const Qt::KeyboardModifiers modifiers = key.keyboardModifiers();
    const Qt::Key code = key.key();
    const bool with_shift = modifiers.testFlag(Qt::ShiftModifier);
    if (modifiers.testFlag(Qt::MetaModifier)) {
        return KeyProblem::OfTheDesktop;
    }
    if (modifiers == Qt::AltModifier &&
        (code == Qt::Key_F4 || code == Qt::Key_Tab || code == Qt::Key_Space)) {
        return KeyProblem::OfTheDesktop;
    }
    if (modifiers.testFlags(Qt::ControlModifier | Qt::AltModifier) &&
        (is_function_key(code) || code == Qt::Key_Delete || code == Qt::Key_Backspace)) {
        return KeyProblem::OfTheDesktop; // the text consoles
    }
    const bool plain = !modifiers.testAnyFlags(Qt::ControlModifier | Qt::AltModifier);
    static constexpr std::array always{Qt::Key_Escape, Qt::Key_Tab, Qt::Key_Backtab};
    if ((plain && std::ranges::contains(always, code)) ||
        (modifiers == Qt::AltModifier && ((code >= Qt::Key_1 && code <= Qt::Key_9) ||
                                          code == Qt::Key_Return || code == Qt::Key_Enter))) {
        return KeyProblem::Fixed;
    }
    if (plain && !is_function_key(code)) {
        return moves_in_text(combined) && code != Qt::Key_Backspace && !with_shift
                   ? KeyProblem::Fixed
                   : KeyProblem::TypesText;
    }
    return KeyProblem::None;
}

bool moves_in_text(int combined) {
    static constexpr std::array keys{
        Qt::Key_Left, Qt::Key_Right,  Qt::Key_Up,       Qt::Key_Down,   Qt::Key_Home,
        Qt::Key_End,  Qt::Key_PageUp, Qt::Key_PageDown, Qt::Key_Delete, Qt::Key_Backspace};
    const QKeyCombination key = QKeyCombination::fromCombined(combined);
    return !key.keyboardModifiers().testFlag(Qt::AltModifier) &&
           std::ranges::contains(keys, key.key());
}

} // namespace ord
