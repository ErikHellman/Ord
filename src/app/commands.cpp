// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "commands.h"

#include <QCoreApplication>
#include <QKeySequence>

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
constexpr auto git = QT_TRANSLATE_NOOP("Command", "Git");
constexpr auto annotate = QT_TRANSLATE_NOOP("Command", "Annotate a PDF");
constexpr auto app = QT_TRANSLATE_NOOP("Command", "Ord");

constexpr std::array table{
    Command{CommandId::Palette, "palette", QT_TRANSLATE_NOOP("Command", "Find Everything"), app,
            keys<ctrl + Qt::Key_K, ctrl + Qt::Key_P, ctrl + shift + Qt::Key_P>},
    Command{CommandId::Shortcuts, "shortcuts", QT_TRANSLATE_NOOP("Command", "Keyboard Shortcuts"),
            app,
            keys<static_cast<int>(Qt::Key_F1), ctrl + shift + Qt::Key_Question,
                 ctrl + Qt::Key_Question>},
    Command{CommandId::Help, "help", QT_TRANSLATE_NOOP("Command", "Help"), app,
            keys<shift + Qt::Key_F1>},
    Command{CommandId::Settings, "settings", QT_TRANSLATE_NOOP("Command", "Settings"), app,
            keys<ctrl + Qt::Key_Comma>},
    Command{CommandId::NewTab, "new-tab", QT_TRANSLATE_NOOP("Command", "New Tab"), files,
            keys<ctrl + Qt::Key_N, ctrl + Qt::Key_T>},
    Command{CommandId::NewWindow, "new-window", QT_TRANSLATE_NOOP("Command", "New Window"), files,
            keys<ctrl + shift + Qt::Key_N>},
    Command{CommandId::Open, "open", QT_TRANSLATE_NOOP("Command", "Open…"), files,
            keys<ctrl + Qt::Key_O>},
    Command{CommandId::OpenFolder, "open-folder", QT_TRANSLATE_NOOP("Command", "Open Folder…"),
            files, keys<ctrl + shift + Qt::Key_O>},
    Command{CommandId::OpenRemote, "open-remote", QT_TRANSLATE_NOOP("Command", "Open Remote…"),
            files, keys<ctrl + alt + Qt::Key_O>},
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
        keys<ctrl + shift + Qt::Key_Tab, ctrl + shift + Qt::Key_Backtab, ctrl + Qt::Key_PageUp>},
    Command{CommandId::MoveTabToNewWindow,
            "move-tab-to-new-window",
            QT_TRANSLATE_NOOP("Command", "Move Tab to New Window"),
            files,
            {}},
    Command{CommandId::MergeWindows,
            "merge-windows",
            QT_TRANSLATE_NOOP("Command", "Merge All Windows"),
            files,
            {}},
    Command{CommandId::SplitEditor, "split-editor", QT_TRANSLATE_NOOP("Command", "Split Editor"),
            files, keys<ctrl + Qt::Key_Backslash>},
    Command{CommandId::FocusLeft, "focus-left",
            QT_TRANSLATE_NOOP("Command", "Keyboard to the Left Side"), files,
            keys<ctrl + alt + Qt::Key_Left>},
    Command{CommandId::FocusRight, "focus-right",
            QT_TRANSLATE_NOOP("Command", "Keyboard to the Right Side"), files,
            keys<ctrl + alt + Qt::Key_Right>},
    Command{
        CommandId::SwapSides, "swap-sides", QT_TRANSLATE_NOOP("Command", "Swap Sides"), files, {}},
    Command{CommandId::MoveTabToOtherSide,
            "move-tab-to-other-side",
            QT_TRANSLATE_NOOP("Command", "Move Tab to Other Side"),
            files,
            {}},
    Command{.id = CommandId::Undo,
            .name = "undo",
            .title = QT_TRANSLATE_NOOP("Command", "Undo"),
            .group = edit,
            .keys = keys<ctrl + Qt::Key_Z>,
            .by_focus = true},
    Command{.id = CommandId::Redo,
            .name = "redo",
            .title = QT_TRANSLATE_NOOP("Command", "Redo"),
            .group = edit,
            .keys = keys<ctrl + shift + Qt::Key_Z, ctrl + Qt::Key_Y>,
            .by_focus = true},
    Command{.id = CommandId::Cut,
            .name = "cut",
            .title = QT_TRANSLATE_NOOP("Command", "Cut"),
            .group = edit,
            .keys = keys<ctrl + Qt::Key_X>,
            .by_focus = true},
    Command{.id = CommandId::Copy,
            .name = "copy",
            .title = QT_TRANSLATE_NOOP("Command", "Copy"),
            .group = edit,
            .keys = keys<ctrl + Qt::Key_C>,
            .by_focus = true},
    Command{.id = CommandId::Paste,
            .name = "paste",
            .title = QT_TRANSLATE_NOOP("Command", "Paste"),
            .group = edit,
            .keys = keys<ctrl + Qt::Key_V>,
            .by_focus = true},
    Command{.id = CommandId::SelectAll,
            .name = "select-all",
            .title = QT_TRANSLATE_NOOP("Command", "Select All"),
            .group = edit,
            .keys = keys<ctrl + Qt::Key_A>,
            .by_focus = true},
    Command{CommandId::GoToLine, "go-to-line", QT_TRANSLATE_NOOP("Command", "Go to Line…"), edit,
            keys<ctrl + Qt::Key_L>},
    Command{CommandId::PickLanguage, "pick-language", QT_TRANSLATE_NOOP("Command", "Language…"),
            edit, keys<ctrl + shift + Qt::Key_L>},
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
    Command{CommandId::FormatDocument, "format-document",
            QT_TRANSLATE_NOOP("Command", "Format Document"), edit, keys<ctrl + shift + Qt::Key_I>},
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
    Command{CommandId::ShowSelection, "show-selection",
            QT_TRANSLATE_NOOP("Command", "Scroll to Selection"), find, keys<ctrl + Qt::Key_J>},
    Command{CommandId::UseSelectionForFind, "use-selection-for-find",
            QT_TRANSLATE_NOOP("Command", "Use Selection for Find"), find, keys<ctrl + Qt::Key_E>},
    Command{CommandId::ToggleSidebar, "toggle-sidebar", QT_TRANSLATE_NOOP("Command", "Sidebar"),
            view, keys<ctrl + Qt::Key_B>},
    Command{CommandId::FocusSidebar, "focus-sidebar",
            QT_TRANSLATE_NOOP("Command", "Keyboard to the Sidebar or Back"), view,
            keys<ctrl + shift + Qt::Key_E>},
    Command{CommandId::WrapLines, "wrap-lines", QT_TRANSLATE_NOOP("Command", "Wrap Lines"), view,
            keys<alt + Qt::Key_Z>},
    Command{CommandId::Preview, "preview", QT_TRANSLATE_NOOP("Command", "Preview"), view,
            keys<ctrl + alt + Qt::Key_P>},
    Command{CommandId::PreviewToSide, "preview-to-side",
            QT_TRANSLATE_NOOP("Command", "Preview to the Side"), view,
            keys<ctrl + alt + shift + Qt::Key_P>},
    Command{CommandId::SyncScrolling,
            "sync-scrolling",
            QT_TRANSLATE_NOOP("Command", "Sync Scrolling"),
            view,
            {}},
    Command{CommandId::FollowFile,
            "follow-file",
            QT_TRANSLATE_NOOP("Command", "Follow File"),
            view,
            {}},
    Command{CommandId::HexView, "hex", QT_TRANSLATE_NOOP("Command", "Hex"), view,
            keys<ctrl + alt + Qt::Key_X>},
    Command{CommandId::HexEditing,
            "hex-editing",
            QT_TRANSLATE_NOOP("Command", "Enable Hex Editing…"),
            view,
            {}},
    Command{CommandId::LineNumbers,
            "line-numbers",
            QT_TRANSLATE_NOOP("Command", "Line Numbers"),
            view,
            {}},
    Command{CommandId::Fold, "fold", QT_TRANSLATE_NOOP("Command", "Fold"), view,
            keys<ctrl + shift + Qt::Key_BracketLeft, ctrl + shift + Qt::Key_BraceLeft>},
    Command{CommandId::Unfold, "unfold", QT_TRANSLATE_NOOP("Command", "Unfold"), view,
            keys<ctrl + shift + Qt::Key_BracketRight, ctrl + shift + Qt::Key_BraceRight>},
    Command{CommandId::FoldAll, "fold-all", QT_TRANSLATE_NOOP("Command", "Fold All"), view,
            keys<ctrl + alt + Qt::Key_BracketLeft>},
    Command{CommandId::UnfoldAll, "unfold-all", QT_TRANSLATE_NOOP("Command", "Unfold All"), view,
            keys<ctrl + alt + Qt::Key_BracketRight>},
    Command{CommandId::GitBlame, "git-blame", QT_TRANSLATE_NOOP("Command", "Git Blame"), git,
            keys<ctrl + shift + Qt::Key_B>},
    Command{CommandId::ShowBlame, "show-blame", QT_TRANSLATE_NOOP("Command", "Show Blame for Line"),
            git, keys<ctrl + alt + Qt::Key_B>},
    Command{
        CommandId::GitChanges, "git-changes", QT_TRANSLATE_NOOP("Command", "Git Changes"), git, {}},
    Command{CommandId::ShowChange, "show-change", QT_TRANSLATE_NOOP("Command", "Show Change"), git,
            keys<ctrl + alt + Qt::Key_C>},
    Command{CommandId::NextChange, "next-change", QT_TRANSLATE_NOOP("Command", "Next Change"), git,
            keys<ctrl + alt + Qt::Key_Down>},
    Command{CommandId::PreviousChange, "previous-change",
            QT_TRANSLATE_NOOP("Command", "Previous Change"), git, keys<ctrl + alt + Qt::Key_Up>},
    Command{CommandId::RevertChange,
            "revert-change",
            QT_TRANSLATE_NOOP("Command", "Revert Change"),
            git,
            {}},
    Command{CommandId::AnnotationBar, "annotation-bar",
            QT_TRANSLATE_NOOP("Command", "Annotation Bar"), annotate, keys<ctrl + alt + Qt::Key_A>},
    Command{CommandId::Highlight, "highlight", QT_TRANSLATE_NOOP("Command", "Highlight"), annotate,
            keys<ctrl + alt + Qt::Key_H>},
    Command{CommandId::Underline, "underline", QT_TRANSLATE_NOOP("Command", "Underline"), annotate,
            keys<ctrl + alt + Qt::Key_U>},
    Command{CommandId::Strikethrough,
            "strikethrough",
            QT_TRANSLATE_NOOP("Command", "Strikethrough"),
            annotate,
            {}},
    Command{CommandId::AddNote, "add-note", QT_TRANSLATE_NOOP("Command", "Note"), annotate,
            keys<ctrl + alt + Qt::Key_N>},
    Command{CommandId::AddTextBox, "add-text-box", QT_TRANSLATE_NOOP("Command", "Text Box"),
            annotate, keys<ctrl + alt + Qt::Key_E>},
    Command{CommandId::Pen, "pen", QT_TRANSLATE_NOOP("Command", "Pen"), annotate,
            keys<ctrl + alt + Qt::Key_I>},
    Command{CommandId::ZoomIn, "zoom-in", QT_TRANSLATE_NOOP("Command", "Bigger Text"), view,
            keys<ctrl + Qt::Key_Plus, ctrl + shift + Qt::Key_Plus, ctrl + Qt::Key_Equal>},
    Command{CommandId::ZoomOut, "zoom-out", QT_TRANSLATE_NOOP("Command", "Smaller Text"), view,
            keys<ctrl + Qt::Key_Minus>},
    Command{CommandId::ZoomReset, "zoom-reset", QT_TRANSLATE_NOOP("Command", "Actual Size"), view,
            keys<ctrl + Qt::Key_0>},
    Command{CommandId::FullScreen, "full-screen", QT_TRANSLATE_NOOP("Command", "Full Screen"), view,
            keys<static_cast<int>(Qt::Key_F11)>},
    Command{CommandId::Quit, "quit", QT_TRANSLATE_NOOP("Command", "Quit"), app,
            keys<ctrl + Qt::Key_Q>},
};

constexpr std::array other_keys{
    FixedKey{QT_TRANSLATE_NOOP("Command", "Go to tab 1 to 9"), files,
             QT_TRANSLATE_NOOP("Command", "Alt 1–9")},
    FixedKey{QT_TRANSLATE_NOOP("Command", "Close a tab with the mouse"), files,
             QT_TRANSLATE_NOOP("Command", "Middle-click")},
    FixedKey{QT_TRANSLATE_NOOP("Command", "Open to the side"), files,
             QT_TRANSLATE_NOOP("Command", "Alt Click")},
    FixedKey{QT_TRANSLATE_NOOP("Command", "Open to the side, in a list"), files,
             QT_TRANSLATE_NOOP("Command", "Alt ↵")},
    FixedKey{QT_TRANSLATE_NOOP("Command", "Indent"), edit, QT_TRANSLATE_NOOP("Command", "Tab")},
    FixedKey{QT_TRANSLATE_NOOP("Command", "Indent less"), edit,
             QT_TRANSLATE_NOOP("Command", "Shift Tab")},
    FixedKey{QT_TRANSLATE_NOOP("Command", "New line without indentation"), edit,
             QT_TRANSLATE_NOOP("Command", "Alt Return")},
    FixedKey{QT_TRANSLATE_NOOP("Command", "Add or remove a caret"), edit,
             QT_TRANSLATE_NOOP("Command", "Ctrl Shift Click")},
    FixedKey{QT_TRANSLATE_NOOP("Command", "Back to one caret"), edit,
             QT_TRANSLATE_NOOP("Command", "Escape")},
    FixedKey{QT_TRANSLATE_NOOP("Command", "Select a word"), edit,
             QT_TRANSLATE_NOOP("Command", "Double-click")},
    FixedKey{QT_TRANSLATE_NOOP("Command", "Select a line"), edit,
             QT_TRANSLATE_NOOP("Command", "Triple-click")},
    FixedKey{QT_TRANSLATE_NOOP("Command", "Move by words"), edit,
             QT_TRANSLATE_NOOP("Command", "Ctrl ← →")},
    FixedKey{QT_TRANSLATE_NOOP("Command", "Start or end of the text"), edit,
             QT_TRANSLATE_NOOP("Command", "Ctrl Home End")},
    FixedKey{QT_TRANSLATE_NOOP("Command", "Next or previous annotation"), annotate,
             QT_TRANSLATE_NOOP("Command", "Ctrl Alt ↓ ↑")},
    FixedKey{QT_TRANSLATE_NOOP("Command", "Move an annotation, or farther with Shift"), annotate,
             QT_TRANSLATE_NOOP("Command", "Arrow keys")},
    FixedKey{QT_TRANSLATE_NOOP("Command", "Write in a note or a text box"), annotate,
             QT_TRANSLATE_NOOP("Command", "Return")},
    FixedKey{QT_TRANSLATE_NOOP("Command", "Delete an annotation"), annotate,
             QT_TRANSLATE_NOOP("Command", "Delete")},
    FixedKey{QT_TRANSLATE_NOOP("Command", "Zoom with the mouse"), view,
             QT_TRANSLATE_NOOP("Command", "Ctrl Wheel")},
};

} // namespace

std::span<const FixedKey> fixed_keys() {
    return other_keys;
}

QStringList key_caps(int combined) {
    const QKeyCombination key = QKeyCombination::fromCombined(combined);
    QStringList caps;
    const auto add = [&](Qt::KeyboardModifier modifier, const char* name) {
        if (key.keyboardModifiers().testFlag(modifier)) {
            caps.append(QCoreApplication::translate("Command", name));
        }
    };
    add(Qt::ControlModifier, QT_TRANSLATE_NOOP("Command", "Ctrl"));
    add(Qt::AltModifier, QT_TRANSLATE_NOOP("Command", "Alt"));
    add(Qt::ShiftModifier, QT_TRANSLATE_NOOP("Command", "Shift"));
    add(Qt::MetaModifier, QT_TRANSLATE_NOOP("Command", "Super"));
    switch (key.key()) {
    case Qt::Key_Up:
        caps.append(QStringLiteral("↑"));
        break;
    case Qt::Key_Left:
        caps.append(QStringLiteral("←"));
        break;
    case Qt::Key_Right:
        caps.append(QStringLiteral("→"));
        break;
    case Qt::Key_Down:
        caps.append(QStringLiteral("↓"));
        break;
    case Qt::Key_Backtab: // the same key for the user
        caps.append(key_caps(Qt::Key_Tab));
        break;
    default:
        caps.append(QKeySequence(key.key()).toString(QKeySequence::NativeText));
    }
    return caps;
}

std::span<const Command> commands() {
    return table;
}

} // namespace ord
