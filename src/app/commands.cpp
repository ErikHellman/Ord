// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "commands.h"

#include <QCoreApplication>

#include <algorithm>
#include <array>

namespace ord {
namespace {

constexpr int ctrl = Qt::ControlModifier;
constexpr int shift = Qt::ShiftModifier;
constexpr int alt = Qt::AltModifier;

template <int... Keys>
constexpr std::array<int, sizeof...(Keys)> keys{Keys...};

constexpr auto files = QT_TRANSLATE_NOOP("Command", "Files and tabs");
constexpr auto edit = QT_TRANSLATE_NOOP("Command", "Edit");
constexpr auto find = QT_TRANSLATE_NOOP("Command", "Find and replace");
constexpr auto view = QT_TRANSLATE_NOOP("Command", "View");
constexpr auto app = QT_TRANSLATE_NOOP("Command", "Ord");

constexpr std::array table{
    Command{CommandId::NewTab, "new-tab", QT_TRANSLATE_NOOP("Command", "New Tab"), files,
            keys<ctrl + Qt::Key_N, ctrl + Qt::Key_T>},
    Command{CommandId::NewWindow, "new-window", QT_TRANSLATE_NOOP("Command", "New Window"), files,
            keys<ctrl + shift + Qt::Key_N>},
    Command{CommandId::Open, "open", QT_TRANSLATE_NOOP("Command", "Open…"), files,
            keys<ctrl + Qt::Key_O>},
    Command{CommandId::Save, "save", QT_TRANSLATE_NOOP("Command", "Save"), files,
            keys<ctrl + Qt::Key_S>},
    Command{CommandId::SaveAs, "save-as", QT_TRANSLATE_NOOP("Command", "Save As…"), files,
            keys<ctrl + shift + Qt::Key_S>},
    Command{
        CommandId::Revert, "revert", QT_TRANSLATE_NOOP("Command", "Revert to Saved"), files, {}},
    Command{CommandId::CloseTab, "close-tab", QT_TRANSLATE_NOOP("Command", "Close Tab"), files,
            keys<ctrl + Qt::Key_W>},
    Command{CommandId::CloseWindow, "close-window", QT_TRANSLATE_NOOP("Command", "Close Window"),
            files, keys<ctrl + shift + Qt::Key_W>},
    Command{CommandId::NextTab, "next-tab", QT_TRANSLATE_NOOP("Command", "Next Tab"), files,
            keys<ctrl + Qt::Key_Tab, ctrl + Qt::Key_PageDown>},
    Command{
        CommandId::PreviousTab, "previous-tab", QT_TRANSLATE_NOOP("Command", "Previous Tab"), files,
        keys<ctrl + shift + Qt::Key_Backtab, ctrl + shift + Qt::Key_Tab, ctrl + Qt::Key_PageUp>},
    Command{CommandId::ShiftRight, "shift-right", QT_TRANSLATE_NOOP("Command", "Shift Right"), edit,
            keys<ctrl + Qt::Key_BracketRight>},
    Command{CommandId::ShiftLeft, "shift-left", QT_TRANSLATE_NOOP("Command", "Shift Left"), edit,
            keys<ctrl + Qt::Key_BracketLeft>},
    Command{CommandId::InsertTab,
            "insert-tab",
            QT_TRANSLATE_NOOP("Command", "Type a Tab Character"),
            edit,
            {}},
    Command{CommandId::ToggleComment, "toggle-comment",
            QT_TRANSLATE_NOOP("Command", "Toggle Comment"), edit,
            keys<ctrl + Qt::Key_Slash, ctrl + shift + Qt::Key_Slash>},
    Command{CommandId::UpperCase,
            "upper-case",
            QT_TRANSLATE_NOOP("Command", "Make Upper Case"),
            edit,
            {}},
    Command{CommandId::LowerCase,
            "lower-case",
            QT_TRANSLATE_NOOP("Command", "Make Lower Case"),
            edit,
            {}},
    Command{
        CommandId::Capitalize, "capitalize", QT_TRANSLATE_NOOP("Command", "Capitalize"), edit, {}},
    Command{CommandId::AddCaretAbove, "add-caret-above",
            QT_TRANSLATE_NOOP("Command", "Add Caret Above"), edit, keys<ctrl + shift + Qt::Key_Up>},
    Command{CommandId::AddCaretBelow, "add-caret-below",
            QT_TRANSLATE_NOOP("Command", "Add Caret Below"), edit,
            keys<ctrl + shift + Qt::Key_Down>},
    Command{CommandId::MultiLine, "multi-line", QT_TRANSLATE_NOOP("Command", "Multi-Line Editing"),
            edit, keys<ctrl + shift + Qt::Key_M>},
    Command{CommandId::Find, "find", QT_TRANSLATE_NOOP("Command", "Find…"), find,
            keys<ctrl + Qt::Key_F>},
    Command{CommandId::Replace, "replace", QT_TRANSLATE_NOOP("Command", "Find and Replace…"), find,
            keys<ctrl + Qt::Key_H>},
    Command{CommandId::FindNext, "find-next", QT_TRANSLATE_NOOP("Command", "Find Next"), find,
            keys<static_cast<int>(Qt::Key_F3), ctrl + Qt::Key_G>},
    Command{CommandId::FindPrevious, "find-previous", QT_TRANSLATE_NOOP("Command", "Find Previous"),
            find, keys<shift + Qt::Key_F3, ctrl + shift + Qt::Key_G>},
    Command{CommandId::UseSelectionForFind, "use-selection-for-find",
            QT_TRANSLATE_NOOP("Command", "Use Selection for Find"), find, keys<ctrl + Qt::Key_E>},
    Command{CommandId::WrapLines, "wrap-lines", QT_TRANSLATE_NOOP("Command", "Wrap Lines"), view,
            keys<alt + Qt::Key_Z>},
    Command{CommandId::LineNumbers,
            "line-numbers",
            QT_TRANSLATE_NOOP("Command", "Line Numbers"),
            view,
            {}},
    Command{CommandId::ZoomIn, "zoom-in", QT_TRANSLATE_NOOP("Command", "Bigger Text"), view,
            keys<ctrl + Qt::Key_Plus, ctrl + shift + Qt::Key_Plus, ctrl + Qt::Key_Equal>},
    Command{CommandId::ZoomOut, "zoom-out", QT_TRANSLATE_NOOP("Command", "Smaller Text"), view,
            keys<ctrl + Qt::Key_Minus>},
    Command{CommandId::ZoomReset, "zoom-reset", QT_TRANSLATE_NOOP("Command", "Actual Size"), view,
            keys<ctrl + Qt::Key_0>},
    Command{CommandId::Quit, "quit", QT_TRANSLATE_NOOP("Command", "Quit"), app,
            keys<ctrl + Qt::Key_Q>},
};

} // namespace

std::span<const Command> commands() {
    return table;
}

const Command* command_for(QKeyCombination key) {
    // Keys of the number pad are the same as the others.
    const int wanted =
        QKeyCombination(key.keyboardModifiers() & ~Qt::KeypadModifier, key.key()).toCombined();
    const auto* const found = std::ranges::find_if(table, [wanted](const Command& command) {
        return std::ranges::contains(command.keys, wanted);
    });
    return found != table.end() ? found : nullptr;
}

} // namespace ord
