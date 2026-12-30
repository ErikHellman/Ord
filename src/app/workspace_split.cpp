// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
// Two tabs next to each other, and the menu of a tab.
#include "count_use.h"
#include "desktop_actions.h"
#include "editor_view.h"
#include "settings.h"
#include "storage.h"
#include "workspace.h"

#include <QCoreApplication>

#include <algorithm>
#include <array>

namespace ord {

using namespace Qt::StringLiterals;

// ---------------------------------------------------------------- sides

GitFile* Workspace::gitOf(Document* document) const {
    if (document == nullptr) {
        return nullptr;
    }
    auto* git = document->findChild<GitFile*>(Qt::FindDirectChildrenOnly);
    return git != nullptr ? git : new GitFile(document, services_.git);
}

Search* Workspace::searchOf(const Document* document) const {
    const auto found = searches_.find(document);
    return found != searches_.end() ? found->second.get() : nullptr;
}

void Workspace::updateSides() {
    Document* const now = document();
    Document* const left = beside_ != nullptr && beside_left_ ? beside_.get() : now;
    Document* const right = beside_ == nullptr ? nullptr : beside_left_ ? now : beside_.get();
    // A document has one view at a time, which keeps its scroll position when it leaves.
    if (left != nullptr && left == right_.document()) {
        right_.show(nullptr, nullptr, nullptr);
    }
    if (right != nullptr && right == left_.document()) {
        left_.show(nullptr, nullptr, nullptr);
    }
    for (Document* document : {left, right}) {
        if (document != nullptr) {
            document->openNow();
        }
    }
    left_.show(left, gitOf(left), searchOf(left));
    right_.show(right, gitOf(right), searchOf(right));
    const bool was_right = right_.active();
    left_.setActive(!(beside_ != nullptr && beside_left_));
    right_.setActive(beside_ != nullptr && beside_left_);
    if (was_right != right_.active()) {
        Q_EMIT sideChanged();
    }
    if (shown_beside_ != beside_) {
        shown_beside_ = beside_;
        Q_EMIT splitChanged();
        namesChanged();
    }
    Q_EMIT sessionChanged();
}

// The tab that the user saw before this one
Document* Workspace::previousTab() const {
    const auto found = std::ranges::find_if(
        history_.rbegin(), history_.rend(), [this](const QPointer<Document>& entry) {
            return entry != nullptr && entry != document() && indexOf(entry) >= 0;
        });
    return found != history_.rend() ? found->get() : nullptr;
}

void Workspace::setSplitPart(double part) {
    part = std::clamp(part, 0.05, 0.95);
    if (part != split_part_) {
        split_part_ = part;
        Q_EMIT splitPartChanged();
        Q_EMIT sessionChanged();
    }
}

void Workspace::activateOther() {
    if (beside_ != nullptr) {
        Document* const next = beside_;
        beside_ = document();
        beside_left_ = !beside_left_;
        show(indexOf(next));
    }
}

void Workspace::endSplit() {
    if (beside_ != nullptr) {
        beside_ = nullptr;
        show(current_);
    }
}

void Workspace::split() {
    if (beside_ != nullptr) {
        endSplit();
    } else if (Document* const other = previousTab()) {
        beside_ = other;
        beside_left_ = false;
        show(current_);
    } else if (picker_ == nullptr) {
        openPicker(Picker::Mode::Everything);
        picker_->setAside(true);
    }
}

void Workspace::showTabAside(int index) {
    countSplit("tab", [this, index] { showAside(index); });
}

void Workspace::showAside(int index) {
    if (index < 0 || index >= count()) {
        return;
    }
    Document* const wanted = documentAt(index);
    if (wanted == beside_) {
        activateOther();
    } else if (wanted != document()) {
        if (picker_ != nullptr) {
            picker_->cancel();
        }
        // The keyboard goes to the other side, and what it leaves stays.
        beside_left_ = beside_ == nullptr || !beside_left_;
        beside_ = document();
        show(index);
    }
    Q_EMIT editorWanted();
}

void Workspace::openAside(const std::filesystem::path& file) {
    Document* const before = document();
    if (before == nullptr || before->unused()) {
        openFile(file);
        return;
    }
    if (const int open = find(file); open >= 0) {
        keepTab(documentAt(open));
        showAside(open);
        return;
    }
    // Opens on this side, and then the two change places.
    Document* const other = beside_;
    const bool left = beside_left_;
    Document* const added = openFile(file);
    beside_ = before;
    beside_left_ = other == nullptr || !left;
    show(indexOf(added));
}

// On the half where the user drops it
void Workspace::showOn(Document* wanted, bool left) {
    Document* other = document();
    if (wanted == other) {
        other = beside_ != nullptr ? beside_.get() : previousTab();
    } else if (beside_ != nullptr && wanted != beside_ && left != beside_left_) {
        other = beside_; // the drop is on the side with the keyboard
    }
    if (other == nullptr) {
        return;
    }
    beside_ = other;
    beside_left_ = !left;
    show(indexOf(wanted));
}

void Workspace::swapSides() {
    if (beside_ != nullptr) {
        beside_left_ = !beside_left_;
        show(current_);
    }
}

void Workspace::dropOnSide(bool left) {
    if (dropped_ == nullptr && !takeDragged(-1)) {
        return;
    }
    if (Document* const document = std::exchange(dropped_, nullptr)) {
        countSplit("drag", [&] { showOn(document, left); });
    }
}

void Workspace::openUrlsOnSide(const QList<QUrl>& urls, bool left) {
    openUrls(urls);
    if (document() != nullptr) {
        countSplit("drag", [&] { showOn(document(), left); });
    }
}

// ---------------------------------------------------------------- menu of a tab

namespace {

enum class TabAction : std::uint8_t {
    Aside,
    Keep,
    Close,
    CloseOthers,
    NewWindow,
    ShowInFiles,
    CopyPath
};

} // namespace

QVariantList Workspace::tabChoices() const {
    QVariantList all;
    for (const int action : tabActions()) {
        QString label;
        QString keys;
        switch (static_cast<TabAction>(action)) {
        case TabAction::Aside:
            label = tr("Open to the Side");
            break;
        case TabAction::Keep:
            label = tr("Keep Open");
            break;
        case TabAction::Close:
            label = tr("Close Tab");
            keys = keysOf(u"close-tab"_s).join(u'+');
            break;
        case TabAction::CloseOthers:
            label = tr("Close Other Tabs");
            break;
        case TabAction::NewWindow:
            label = tr("Move Tab to New Window");
            break;
        case TabAction::ShowInFiles:
            label = tr("Show in File Manager");
            break;
        case TabAction::CopyPath:
            label = tr("Copy Path");
            break;
        }
        all.push_back(QVariantMap{{u"label"_s, label}, {u"checked"_s, false}, {u"keys"_s, keys}});
    }
    return all;
}

QList<int> Workspace::tabActions() const {
    QList<int> actions;
    if (menu_tab_ == nullptr) {
        return actions;
    }
    const auto add = [&actions](TabAction action) { actions.append(static_cast<int>(action)); };
    if (count() > 1 && menu_tab_ != document()) {
        add(TabAction::Aside);
    }
    if (menu_tab_ == preview_) {
        add(TabAction::Keep);
    }
    add(TabAction::Close);
    if (count() > 1) {
        add(TabAction::CloseOthers);
        add(TabAction::NewWindow);
    }
    if (!menu_tab_->file().empty()) {
        add(TabAction::ShowInFiles);
        add(TabAction::CopyPath);
    }
    return actions;
}

void Workspace::chooseForTab(int index) {
    const QList<int> actions = tabActions();
    if (index < 0 || index >= actions.size()) {
        return;
    }
    const int tab = indexOf(menu_tab_);
    switch (static_cast<TabAction>(actions.at(index))) {
    case TabAction::Aside:
        countSplit("tab", [this, tab] { showAside(tab); });
        break;
    case TabAction::Keep:
        keepTab(menu_tab_);
        break;
    case TabAction::Close:
        close(tab);
        break;
    case TabAction::CloseOthers: {
        std::vector<Document*> others;
        for (const auto& each : tabs_) {
            if (each.get() != menu_tab_) {
                others.push_back(each.get());
            }
        }
        closeAll(others, false);
        break;
    }
    case TabAction::NewWindow:
        Q_EMIT moveToNewWindow(tab);
        break;
    case TabAction::ShowInFiles:
        show_in_file_manager(menu_tab_->file());
        break;
    case TabAction::CopyPath:
        copy_text(menu_tab_->path());
        break;
    }
}

} // namespace ord
