// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
// The folder of a window: its sidebar, the tab for previews, and the actions on its files.
#include "count_use.h"
#include "desktop_actions.h"
#include "editor_view.h"
#include "file_chooser.h"
#include "remotes.h"
#include "settings.h"
#include "storage.h"
#include "workspace.h"

#include "core/file.h"
#include "core/large_text.h"

#include <QCoreApplication>
#include <QDir>

#include <algorithm>
#include <array>
#include <future>

namespace ord {

using namespace Qt::StringLiterals;

namespace {

std::filesystem::path to_path(const QString& path) {
    return path.toStdString();
}

QString to_text(const std::filesystem::path& path) {
    return QString::fromStdString(path.string());
}

} // namespace

void Workspace::setFolder(const std::filesystem::path& folder, bool connect) {
    folder_ = is_remote(folder)
                  ? std::make_unique<FolderModel>(folder, services_.storage.remotes(), connect)
                  : std::make_unique<FolderModel>(folder);
    QObject::connect(folder_.get(), &FolderModel::told, this,
                     [this](const QString& title, const QString& text) { tell(title, text); });
    Settings& settings = services_.settings;
    settings.addRecentFile(to_text(folder) + (folder == folder.root_path() ? u""_s : u"/"_s));
    if (settings.reopenSubfolders()) {
        services_.storage.run([self = QPointer(this), &storage = services_.storage, folder] {
            std::vector<std::string> open = storage.openFolders().find(folder);
            QMetaObject::invokeMethod(QCoreApplication::instance(),
                                      [self, folder, open = std::move(open)] {
                                          if (self != nullptr && self->folder_ != nullptr &&
                                              self->folder_->root() == folder) {
                                              self->folder_->setOpenFolders(open);
                                          }
                                      });
        });
    }
    QObject::connect(folder_.get(), &FolderModel::openFoldersChanged, this, [this] {
        if (services_.settings.reopenSubfolders()) {
            services_.storage.rememberFolders(folder_->root(), folder_->openFolders());
        }
    });
    folder_repository_ = services_.git.repositoryOf(folder);
    if (folder_repository_ != nullptr) {
        QObject::connect(folder_repository_.get(), &Repository::changed, folder_.get(),
                         [this] { updateFolderMarks(); });
        QObject::connect(folder_.get(), &FolderModel::changedOnDisk, folder_repository_.get(),
                         &Repository::refresh);
    }
    updateFolderMarks();
    findRepository();
    updateFolderTabs();
    Q_EMIT folderChanged();
    Q_EMIT sessionChanged();
}

// ---------------------------------------------------------------- git

void Workspace::findRepository() {
    std::shared_ptr<Repository> now;
    if (document() != nullptr && !document()->file().empty()) {
        now = git_ != nullptr ? git_->repository() : nullptr;
    } else {
        now = folder_repository_;
    }
    if (now != repository_) {
        repository_ = std::move(now);
        Q_EMIT repositoryChanged();
    }
}

void Workspace::updateFolderMarks() {
    if (folder_ == nullptr) {
        return;
    }
    std::map<std::string, FolderModel::Mark> marks;
    if (folder_repository_ != nullptr && services_.settings.gitChanges()) {
        std::string below = folder_->root().lexically_relative(folder_repository_->root()).string();
        below = below == "." ? "" : below + '/';
        for (const auto& [path, mark] : folder_repository_->state().marks) {
            if (path.ends_with('/') && below.starts_with(path)) {
                marks["/"] = FolderModel::Untracked;
            } else if (path.starts_with(below) && path.size() > below.size()) {
                marks[path.substr(below.size())] = static_cast<FolderModel::Mark>(mark);
            }
        }
    }
    folder_->setMarks(marks);
}

void Workspace::setSidebarShown(bool shown) {
    if (shown != sidebar_shown_) {
        sidebar_shown_ = shown;
        Q_EMIT folderChanged();
    }
}

void Workspace::setSidebarActive(bool active) {
    if (active != sidebar_active_) {
        sidebar_active_ = active;
        Q_EMIT sidebarActiveChanged();
    }
}

// The sidebar shows which files have a tab.
void Workspace::updateFolderTabs() {
    if (folder_ == nullptr) {
        return;
    }
    std::map<std::string, FolderModel::TabState> states;
    for (const auto& tab : tabs_) {
        if (!tab->file().empty()) {
            states[folder_->relative(tab->file())] = {
                .tab = tab.get() == preview_ ? FolderModel::PreviewTab : FolderModel::OpenTab,
                .modified = tab->modified(),
                .shown = tab.get() == document() || tab.get() == beside_};
        }
    }
    folder_->setTabs(std::move(states));
}

// ---------------------------------------------------------------- preview tab

void Workspace::preview(const std::filesystem::path& file) {
    if (picker_ != nullptr) {
        picker_->cancel();
    }
    if (const int open = find(file); open >= 0) {
        select(open);
        return;
    }
    auto document = std::make_unique<Document>(&services_.storage);
    Document* added = document.get();
    // Waits a moment for it, so that the text changes together with the title.
    if (is_remote(file)) {
        document->open(file);
    } else if (is_large_file(file)) {
        document->openReadOnly(file);
    } else {
        document->open(file, std::async(std::launch::async, [file] { return load_file(file); }));
    }
    const Document* now = this->document();
    if (preview_ != nullptr && preview_ == beside_) {
        // The file shows on the side with the keyboard, so the two tabs change places.
        beside_ = this->document();
        current_ = indexOf(preview_);
        updateSides();
    }
    if (preview_ != nullptr) {
        const int place = indexOf(preview_);
        replace(place, std::move(document));
        select(place);
    } else if (now != nullptr && now->unused()) {
        replace(current_, std::move(document));
    } else {
        insert(std::move(document), current_ + 1);
        Q_EMIT countChanged();
    }
    preview_ = added;
    namesChanged();
}

// Another document takes over the tab.
void Workspace::replace(int index, std::unique_ptr<Document> document) {
    std::unique_ptr<Document>& place = tabs_[static_cast<std::size_t>(index)];
    rememberPlace(place.get());
    place->discardRecovery();
    prepare(document.get());
    const auto search = searches_.extract(place.get());
    if (!search.empty() && search.mapped()->isOpen()) {
        auto next = std::make_unique<Search>(document.get());
        next->continueFrom(*search.mapped());
        searches_[document.get()] = std::move(next);
    }
    const std::unique_ptr<Document> old = std::exchange(place, std::move(document));
    // The views leave the old one before it goes.
    Q_EMIT dataChanged(this->index(index), this->index(index));
    if (index == current_) {
        show(index);
    }
}

void Workspace::keep(int index) {
    if (index >= 0 && index < count()) {
        keepTab(documentAt(index));
    }
}

void Workspace::keepTab(const Document* document) {
    if (document != nullptr && document == preview_) {
        preview_ = nullptr;
        services_.settings.addRecentFile(document->path());
        namesChanged();
    }
}

// ---------------------------------------------------------------- rows

void Workspace::showRow(int row) {
    if (folder_->isFolder(row)) {
        folder_->setOpen(row, !folder_->isOpen(row));
    } else if (row >= 0 && row < folder_->count()) {
        preview(folder_->fileAt(row));
    }
}

void Workspace::openRow(int row) {
    if (folder_->isFolder(row)) {
        folder_->setOpen(row, !folder_->isOpen(row));
    } else if (row >= 0 && row < folder_->count()) {
        openFile(folder_->fileAt(row));
        Q_EMIT editorWanted();
    }
}

void Workspace::openRowAside(int row) {
    if (row >= 0 && row < folder_->count() && !folder_->isFolder(row)) {
        countSplit("sidebar", [this, row] { openAside(folder_->fileAt(row)); });
        Q_EMIT editorWanted();
    }
}

void Workspace::newFile(int folder_row, const QString& name) {
    const std::filesystem::path file = folder_->fileAt(folder_row) / to_path(name);
    if (const auto place = remote_place(file)) {
        services_.storage.remotes().run(
            this, place->host, [path = place->path](RemoteHost& host) { return host.create(path); },
            [this, file, host = folder_->host()](const RemoteResult<void>& done) {
                if (!done) {
                    tell(tr("The file could not be made"), Remotes::explain(done.error(), host));
                    return;
                }
                folder_->refresh();
                openFile(file);
                Q_EMIT editorWanted();
            });
        return;
    }
    inBackground([file] { return create_file(file); },
                 [this, file](const std::error_code& error) {
                     if (error) {
                         tell(tr("The file could not be made"), error);
                         return;
                     }
                     folder_->refresh();
                     openFile(file);
                     Q_EMIT editorWanted();
                 });
}

void Workspace::renameRow(int row, const QString& name) {
    const std::filesystem::path from = folder_->fileAt(row);
    const std::filesystem::path to = from.parent_path() / to_path(name);
    if (from == to) {
        return;
    }
    if (const auto place = remote_place(from)) {
        services_.storage.remotes().run(
            this, place->host,
            [old = place->path, now = place_on_host(to).path](RemoteHost& host) {
                return host.rename(old, now);
            },
            [this, from, to, host = folder_->host()](const RemoteResult<void>& done) {
                if (!done) {
                    tell(tr("“%1” could not be renamed").arg(to_text(from.filename())),
                         Remotes::explain(done.error(), host));
                    return;
                }
                Q_EMIT fileRenamed(from, to);
                folder_->refresh();
                folder_->reveal(to);
            });
        return;
    }
    inBackground([from, to] { return rename_file(from, to); },
                 [this, from, to](const std::error_code& error) {
                     if (error) {
                         tell(tr("“%1” could not be renamed").arg(to_text(from.filename())), error);
                         return;
                     }
                     Q_EMIT fileRenamed(from, to);
                     folder_->refresh();
                     folder_->reveal(to);
                 });
}

void Workspace::followRename(const std::filesystem::path& from, const std::filesystem::path& to) {
    for (const auto& tab : tabs_) {
        if (tab->file() == from) {
            tab->fileMoved(to);
        }
    }
}

void Workspace::tell(const QString& title, const std::error_code& error) {
    tell(title, QString::fromLocal8Bit(error.message()));
}

void Workspace::tell(const QString& title, const QString& text) {
    ask({.title = title, .text = text, .buttons = {tr("OK")}, .then = {}});
}

template <typename Work, typename Then>
void Workspace::inBackground(Work work, Then then) {
    services_.storage.run([self = QPointer(this), work = std::move(work), then = std::move(then)] {
        auto result = work();
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, then, result] {
            if (self != nullptr) {
                then(result);
            }
        });
    });
}

// ---------------------------------------------------------------- menus

namespace {

enum class RowAction : std::uint8_t {
    Aside,
    NewFile,
    NewWindow,
    ShowInFiles,
    CopyPath,
    CopyRelativePath,
    Rename
};

constexpr std::array file_actions{
    RowAction::Aside,    RowAction::NewWindow,        RowAction::ShowInFiles,
    RowAction::CopyPath, RowAction::CopyRelativePath, RowAction::Rename};
constexpr std::array folder_actions{RowAction::NewFile, RowAction::NewWindow,
                                    RowAction::ShowInFiles, RowAction::CopyPath,
                                    RowAction::CopyRelativePath};
constexpr std::array root_actions{RowAction::NewFile, RowAction::ShowInFiles, RowAction::CopyPath};

std::vector<RowAction> actions_of(const FolderModel& folder, int row) {
    std::vector<RowAction> actions;
    if (row < 0) {
        actions.assign_range(root_actions);
    } else if (folder.isFolder(row)) {
        actions.assign_range(folder_actions);
    } else {
        actions.assign_range(file_actions);
    }
    if (folder.isRemote()) { // The file manager cannot go there.
        std::erase(actions, RowAction::ShowInFiles);
    }
    return actions;
}

} // namespace

QVariantList Workspace::rowChoices() const {
    QVariantList all;
    if (folder_ == nullptr) {
        return all;
    }
    for (const RowAction action : actions_of(*folder_, menu_row_)) {
        QString label;
        QString keys;
        switch (action) {
        case RowAction::Aside:
            label = tr("Open to the Side");
            keys = u"Alt+↵"_s;
            break;
        case RowAction::NewFile:
            label = tr("New File…");
            break;
        case RowAction::NewWindow:
            label = tr("Open in New Window");
            break;
        case RowAction::ShowInFiles:
            label = tr("Show in File Manager");
            break;
        case RowAction::CopyPath:
            label = tr("Copy Path");
            break;
        case RowAction::CopyRelativePath:
            label = tr("Copy Relative Path");
            break;
        case RowAction::Rename:
            label = tr("Rename…");
            keys = u"F2"_s;
            break;
        }
        all.push_back(QVariantMap{{u"label"_s, label}, {u"checked"_s, false}, {u"keys"_s, keys}});
    }
    return all;
}

void Workspace::chooseForRow(int index) {
    if (folder_ == nullptr) {
        return;
    }
    const std::vector<RowAction> actions = actions_of(*folder_, menu_row_);
    if (index < 0 || static_cast<std::size_t>(index) >= actions.size()) {
        return;
    }
    const std::filesystem::path path = folder_->fileAt(menu_row_);
    switch (actions[static_cast<std::size_t>(index)]) {
    case RowAction::Aside:
        openRowAside(menu_row_);
        break;
    case RowAction::NewFile:
        Q_EMIT nameWanted(menu_row_, true);
        break;
    case RowAction::Rename:
        Q_EMIT nameWanted(menu_row_, false);
        break;
    case RowAction::NewWindow:
        if (folder_->isFolder(menu_row_)) {
            Q_EMIT folderWanted(path);
        } else {
            Q_EMIT fileInNewWindowWanted(path);
        }
        break;
    case RowAction::ShowInFiles:
        show_in_file_manager(path);
        break;
    case RowAction::CopyPath:
        copy_text(shown_path(path));
        break;
    case RowAction::CopyRelativePath:
        copy_text(QString::fromStdString(folder_->relative(path)));
        break;
    }
}

void Workspace::openFolderWithDialog() {
    const QString start =
        folder_ != nullptr && !folder_->isRemote() ? folder_->path() : folderOf(document());
    services_.chooser.openFolder(
        window_, start,
        [self = QPointer(this), start](FileChooser::Answer answer, const QStringList& paths) {
            if (self == nullptr) {
                return;
            }
            if (answer == FileChooser::Answer::Chosen) {
                Q_EMIT self->folderWanted(to_path(paths.first()));
            } else if (answer == FileChooser::Answer::NoDialog) {
                self->ask({.title = tr("Open a folder"),
                           .text = tr("This desktop has no file dialog for Ord."),
                           .buttons = {tr("Open"), tr("Cancel")},
                           .input = true,
                           .value = start,
                           .then = [self](int button, const QString& input) {
                               if (button == 0 && !input.isEmpty()) {
                                   Q_EMIT self->folderWanted(to_path(input));
                               }
                           }});
            }
        });
}

} // namespace ord
