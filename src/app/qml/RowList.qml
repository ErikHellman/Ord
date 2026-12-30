// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// Rows of one height, with the usual keys. Pages add their own.
ListView {
    id: rows

    required property int line // the height of a row
    signal scrolledByUser
    signal moved(int row, bool extend) // with the keyboard

    clip: true
    focus: true
    currentIndex: -1
    reuseItems: true
    boundsBehavior: Flickable.StopAtBounds
    highlightMoveDuration: 0
    keyNavigationEnabled: false
    onContentYChanged: if (moving) scrolledByUser()
    footer: Item { width: 1; height: 44 } // for the bar

    function go(row: int, extend: bool): void {
        if (count === 0)
            return;
        currentIndex = Math.max(0, Math.min(count - 1, row));
        positionViewAtIndex(currentIndex, ListView.Contain);
        if (contentY + height - 44 < (currentIndex + 1) * line) // not below the bar
            contentY = Math.max(originY, Math.min(originY + contentHeight - height, (currentIndex + 1) * line + 44 - height));
        moved(currentIndex, extend);
    }
    Keys.onPressed: event => {
        const some = Math.max(1, Math.floor(height / line) - 1);
        const steps = new Map([
            [Qt.Key_Down, currentIndex + 1], [Qt.Key_Up, currentIndex - 1], [Qt.Key_PageDown, currentIndex + some],
            [Qt.Key_PageUp, currentIndex - some], [Qt.Key_Home, 0], [Qt.Key_End, count - 1]
        ]);
        if (!steps.has(event.key))
            return;
        go(steps.get(event.key), (event.modifiers & Qt.ShiftModifier) !== 0);
        event.accepted = true;
    }
}
