// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <QKeyCombination>
#include <QList>
#include <QString>
#include <QStringList>

#include <cstdint>
#include <span>

namespace ord {

enum class CommandId : std::uint8_t {
    Palette,
    Shortcuts,
    Help,
    Settings,
    NewTab,
    NewWindow,
    Open,
    OpenFolder,
    OpenRemote,
    FollowFile,
    Save,
    SaveAs,
    Revert,
    CloseTab,
    CloseWindow,
    Quit,
    NextTab,
    PreviousTab,
    MoveTabToNewWindow,
    MergeWindows,
    SplitEditor,
    FocusLeft,
    FocusRight,
    SwapSides,
    MoveTabToOtherSide,
    ToggleSidebar,
    FocusSidebar,
    WrapLines,
    LineNumbers,
    HexView,
    HexEditing,
    Preview,
    PreviewToSide,
    SyncScrolling,
    ZoomIn,
    ZoomOut,
    ZoomReset,
    FullScreen,
    Find,
    Replace,
    FindNext,
    FindPrevious,
    UseSelectionForFind,
    GoToLine,
    ShowSelection,
    Undo,
    Redo,
    Cut,
    Copy,
    Paste,
    SelectAll,
    PickLanguage,
    ShiftRight,
    ShiftLeft,
    InsertTab,
    ToggleComment,
    FormatDocument,
    UpperCase,
    LowerCase,
    Capitalize,
    AddCaretAbove,
    AddCaretBelow,
    MultiLine,
    Fold,
    Unfold,
    FoldAll,
    UnfoldAll,
    GitBlame,
    ShowBlame,
    GitChanges,
    ShowChange,
    NextChange,
    PreviousChange,
    RevertChange,
    AnnotationBar,
    Highlight,
    Underline,
    Strikethrough,
    AddNote,
    AddTextBox,
    Pen,
};

// Something the user can do with a key, and later with the command palette.
struct Command {
    CommandId id;
    const char* name;  // in the settings file. Never changes.
    const char* title; // to translate
    const char* group;
    std::span<const int> keys; // QKeyCombination::toCombined. The first one is shown.
    // The part of the window with the keyboard does it: a text field has its own undo.
    bool by_focus = false;
};

std::span<const Command> commands();

// Something else that a key or the mouse does, for the list of keys.
struct FixedKey {
    const char* title;
    const char* group;
    const char* keys; // separated by spaces, to translate
};
std::span<const FixedKey> fixed_keys();

// The names of the keys, as they are on a keyboard: "Ctrl", "Shift", "S".
QStringList key_caps(int combined);

} // namespace ord
