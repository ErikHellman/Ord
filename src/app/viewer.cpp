// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "viewer.h"

namespace ord {

bool Viewer::run(CommandId command) {
    switch (command) {
    case CommandId::Save:
    case CommandId::SaveAs:
    case CommandId::Revert:
    case CommandId::Undo:
    case CommandId::Redo:
        return true;
    default:
        return isForText(command);
    }
}

bool Viewer::isForText(CommandId command) {
    switch (command) {
    case CommandId::Cut:
    case CommandId::Copy:
    case CommandId::Paste:
    case CommandId::SelectAll:
    case CommandId::ShiftRight:
    case CommandId::ShiftLeft:
    case CommandId::InsertTab:
    case CommandId::ToggleComment:
    case CommandId::FormatDocument:
    case CommandId::UpperCase:
    case CommandId::LowerCase:
    case CommandId::Capitalize:
    case CommandId::AddCaretAbove:
    case CommandId::AddCaretBelow:
    case CommandId::MultiLine:
    case CommandId::Find:
    case CommandId::Replace:
    case CommandId::FindNext:
    case CommandId::FindPrevious:
    case CommandId::UseSelectionForFind:
    case CommandId::GoToLine:
    case CommandId::PickLanguage:
    case CommandId::Fold:
    case CommandId::Unfold:
    case CommandId::FoldAll:
    case CommandId::UnfoldAll:
    case CommandId::GitBlame:
    case CommandId::ShowBlame:
    case CommandId::ShowChange:
    case CommandId::NextChange:
    case CommandId::PreviousChange:
    case CommandId::RevertChange:
        return true;
    default:
        return false;
    }
}

} // namespace ord
