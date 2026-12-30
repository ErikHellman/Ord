// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <QKeyCombination>
#include <QList>
#include <QString>

#include <cstdint>
#include <span>

namespace ord {

enum class CommandId : std::uint8_t {
    NewTab,
    NewWindow,
    Open,
    Save,
    SaveAs,
    Revert,
    CloseTab,
    CloseWindow,
    Quit,
    NextTab,
    PreviousTab,
    WrapLines,
    LineNumbers,
    ZoomIn,
    ZoomOut,
    ZoomReset,
    Find,
    Replace,
    FindNext,
    FindPrevious,
    UseSelectionForFind,
    ShiftRight,
    ShiftLeft,
    InsertTab,
    ToggleComment,
    UpperCase,
    LowerCase,
    Capitalize,
    AddCaretAbove,
    AddCaretBelow,
    MultiLine,
};

// Something the user can do with a key, and later with the command palette.
struct Command {
    CommandId id;
    const char* name;  // in the settings file. Never changes.
    const char* title; // to translate
    const char* group;
    std::span<const int> keys; // QKeyCombination::toCombined. The first one is shown.
};

std::span<const Command> commands();

// The command of this key, or nothing.
const Command* command_for(QKeyCombination key);

} // namespace ord
