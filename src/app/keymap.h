// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "commands.h"

#include <QMap>

namespace ord {

// The keys of all commands: the usual ones, with the changes of the user.
class Keymap {
public:
    // The first one is shown.
    QList<int> keys(const Command& command) const;
    const Command* command(QKeyCombination key) const;

    bool isChanged(const Command& command) const { return changes_.contains(command.id); }
    qsizetype changes() const { return changes_.size(); }
    // These are then the only keys of this command. Other commands lose them.
    void set(const Command& command, const QList<int>& keys);
    void restore(const Command& command) { changes_.remove(command.id); }
    void restoreAll() { changes_.clear(); }

    // As in the settings file: "Ctrl+S; F2", or empty for no key. What it cannot read is left out.
    static QString toText(const QList<int>& keys);
    static QList<int> fromText(const QString& text);

private:
    QMap<CommandId, QList<int>> changes_;
};

// Why a key cannot start a command
enum class KeyProblem : std::uint8_t { None, TypesText, OfTheDesktop, Fixed };
KeyProblem problem_of(int key);
// If the key does something in a text, which a command would replace
bool moves_in_text(int key);

} // namespace ord
