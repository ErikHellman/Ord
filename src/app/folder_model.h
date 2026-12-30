// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "worker.h"

#include "core/folder.h"

#include <QAbstractListModel>
#include <QFileSystemWatcher>
#include <QTimer>
#include <QtQmlIntegration/qqmlintegration.h>

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace ord {

class Remotes;
struct RemoteError;

// The files of a window, as the rows of a tree. Reads a folder when it opens, and follows what
// other programs change. Paths are relative to the root, with '/'.
class FolderModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the window")
    Q_PROPERTY(QString name READ name CONSTANT FINAL)
    Q_PROPERTY(QString path READ path CONSTANT FINAL)
    Q_PROPERTY(int count READ count NOTIFY countChanged FINAL)
    // Why the root has no rows, or empty
    Q_PROPERTY(QString problem READ problem NOTIFY problemChanged FINAL)
    // For a folder on another computer: its host, and if somebody must ask for a connection
    Q_PROPERTY(QString host READ host CONSTANT FINAL)
    Q_PROPERTY(QString shownPath READ shownPath CONSTANT FINAL)
    Q_PROPERTY(bool waits READ waits NOTIFY problemChanged FINAL)
    Q_PROPERTY(bool connecting READ connecting NOTIFY problemChanged FINAL)
    // The search for names
    Q_PROPERTY(QString query READ query NOTIFY matchesChanged FINAL)
    Q_PROPERTY(int matches READ matches NOTIFY matchesChanged FINAL)
    Q_PROPERTY(int match READ currentMatch NOTIFY matchesChanged FINAL) // from 1, or 0

public:
    enum Role : std::uint16_t {
        NameRole = Qt::UserRole,
        FolderRole,
        OpenRole,
        LevelRole,
        IconRole,
        InkRole, // an index in the syntax colors of the theme, or -1
        TabRole,
        ModifiedRole,
        ShownRole,
        MarkRole
    };
    // Is the file open in a tab?
    enum Tab : std::uint8_t { NoTab, PreviewTab, OpenTab };
    Q_ENUM(Tab)
    // How a file differs from the last commit. The highest one of its files is that of a folder.
    enum Mark : std::uint8_t { NoMark, Untracked, Added, Changed, Conflict };
    Q_ENUM(Mark)
    struct TabState {
        Tab tab = NoTab;
        bool modified = false;
        bool shown = false;
        bool operator==(const TabState&) const = default;
    };

    explicit FolderModel(std::filesystem::path root, QObject* parent = nullptr);
    // On a host. Without `connect`, nothing happens before connectNow().
    FolderModel(std::filesystem::path root, Remotes& remotes, bool connect);
    ~FolderModel() override;

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    const std::filesystem::path& root() const { return root_; }
    QString name() const;
    QString path() const { return QString::fromStdString(root_.string()); }
    int count() const { return static_cast<int>(rows_.size()); }
    QString problem() const { return problem_; }

    std::filesystem::path fileAt(int row) const;
    // The row of a file, or -1 if it does not show
    int rowOf(const std::filesystem::path& file) const;
    // The path from the root, or the whole one of a file that is not in it
    std::string relative(const std::filesystem::path& file) const;
    Q_INVOKABLE bool isFolder(int row) const;
    Q_INVOKABLE bool isOpen(int row) const;
    Q_INVOKABLE void setOpen(int row, bool open);
    Q_INVOKABLE int parentOf(int row) const;
    // Opens the folders above the file, and says revealed() when it has a row.
    void reveal(const std::filesystem::path& file);

    std::vector<std::string> openFolders() const;
    // They open when their folders do.
    void setOpenFolders(const std::vector<std::string>& paths);
    void setTabs(std::map<std::string, TabState> tabs);
    void setMarks(const std::map<std::string, Mark>& marks);
    // Reads the open folders again.
    void refresh();
    // The same, if that needs no new connection.
    void refreshIfConnected();
    bool isRemote() const { return remotes_ != nullptr; }
    QString host() const;
    QString shownPath() const;
    bool waits() const { return waits_; }
    bool connecting() const { return connecting_; }
    Q_INVOKABLE void connectNow();
    Q_INVOKABLE void cancelConnection();

    // All files, for the search of the window. Empty until it is read. Asks for a new one if the
    // folder changed since then.
    std::shared_ptr<const FolderIndex> files();

    QString query() const { return query_; }
    int matches() const { return static_cast<int>(matches_.size()); }
    int currentMatch() const { return match_ + 1; }
    // Goes to the first match at or after this row.
    Q_INVOKABLE void search(const QString& query, int from);
    Q_INVOKABLE void nextMatch(bool forward);

    // Reasons why this name cannot be used in this folder, or empty
    Q_INVOKABLE QString nameProblem(int folder, const QString& name, int renamed = -1) const;

Q_SIGNALS:
    void countChanged();
    void problemChanged();
    void matchesChanged();
    void indexChanged();
    void revealed(int row);
    void openFoldersChanged();
    void changedOnDisk();
    void told(const QString& title, const QString& text); // Why a folder does not open

private:
    struct Node {
        std::string path; // empty for the root
        std::string name;
        bool folder = false;
        bool open = false;
        bool read = false;
        int level = -1;
        std::vector<std::shared_ptr<Node>> children;
    };
    void read(const std::string& path);
    void readRemote(const std::string& path);
    void remoteFailed(const std::string& path, const RemoteError& error);
    void setProblem(const QString& problem);
    void indexRead(const std::shared_ptr<const FolderIndex>& index);
    void show(const std::string& path,
              const std::expected<std::vector<FolderEntry>, std::error_code>& entries);
    void watch();
    Node* find(const std::string& path) const;
    void collect(const Node& node, std::vector<std::shared_ptr<Node>>& rows) const;
    void updateRows();
    void continueReveal();
    void findMatches();
    void showMatch();
    TabState tabOf(const Node& node) const;
    Mark markOf(const Node& node) const;

    std::filesystem::path root_;
    std::shared_ptr<Node> tree_;
    std::vector<std::shared_ptr<Node>> rows_;
    QString problem_;
    Remotes* remotes_ = nullptr;
    bool waits_ = false;
    bool connecting_ = false;
    bool tells_ = false;         // The user asked, so an error of the root shows also with rows.
    std::string opened_;         // by the user, who wants to know why it stays closed
    std::set<std::string> open_; // also those that have no row now
    std::map<std::string, TabState> tabs_;
    std::map<std::string, Mark> marks_; // also of the folders
    std::string wanted_;                // to reveal

    QFileSystemWatcher watcher_;
    QTimer changes_; // waits for more changes
    std::set<std::string> changed_;

    std::shared_ptr<const FolderIndex> index_;
    bool index_old_ = true;
    bool indexing_ = false;
    std::stop_source stop_;

    QString query_;
    std::string search_from_;
    std::vector<std::string> matches_;
    int match_ = -1;

    Worker lists_;
    Worker indexer_;
};

} // namespace ord
