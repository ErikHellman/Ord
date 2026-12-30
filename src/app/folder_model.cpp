// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "folder_model.h"

#include "file_icon.h"
#include "remotes.h"

#include <QCoreApplication>
#include <QPointer>

#include <algorithm>
#include <ranges>

namespace ord {

using namespace Qt::StringLiterals;

namespace {

constexpr std::size_t most_files = 20'000;

// Without letter case and accents
QString folded(const QString& text) {
    QString result;
    for (const QChar character : text.normalized(QString::NormalizationForm_KD)) {
        if (character.category() != QChar::Mark_NonSpacing) {
            result += character;
        }
    }
    return result.toCaseFolded();
}

std::string parent_of(const std::string& path) {
    const std::size_t slash = path.rfind('/');
    return slash == std::string::npos ? std::string() : path.substr(0, slash);
}

std::string name_in(const std::string& path) {
    return path.substr(path.rfind('/') + 1);
}

} // namespace

FolderModel::FolderModel(std::filesystem::path root, QObject* parent)
    : QAbstractListModel(parent), root_(std::move(root)), tree_(std::make_shared<Node>()) {
    tree_->folder = true;
    tree_->open = true;
    changes_.setSingleShot(true);
    changes_.setInterval(80);
    connect(&watcher_, &QFileSystemWatcher::directoryChanged, this, [this](const QString& folder) {
        changed_.insert(relative(folder.toStdString()));
        index_old_ = true;
        if (!changes_.isActive()) {
            changes_.start();
        }
    });
    connect(&changes_, &QTimer::timeout, this, [this] {
        for (const std::string& path : std::exchange(changed_, {})) {
            read(path);
        }
        Q_EMIT changedOnDisk();
    });
    read({});
}

FolderModel::FolderModel(std::filesystem::path root, Remotes& remotes, bool connect)
    : root_(std::move(root)), tree_(std::make_shared<Node>()), remotes_(&remotes),
      waits_(!connect) {
    tree_->folder = true;
    tree_->open = true;
    if (connect) {
        connectNow();
    }
}

FolderModel::~FolderModel() {
    stop_.request_stop();
}

QString FolderModel::name() const {
    const auto place = remote_place(root_);
    const std::string name = place && place->path == "/" ? place->path : root_.filename().string();
    return QString::fromStdString(name.empty() ? root_.string() : name);
}

// ---------------------------------------------------------------- model

int FolderModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : count();
}

QVariant FolderModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= count()) {
        return {};
    }
    const Node& node = *rows_[static_cast<std::size_t>(index.row())];
    switch (role) {
    case NameRole:
        return QString::fromStdString(node.name);
    case FolderRole:
        return node.folder;
    case OpenRole:
        return node.open;
    case LevelRole:
        return node.level;
    case IconRole:
        return node.folder ? QString(u"folder"_s) : QString(icon_of(node.name).shape);
    case InkRole: {
        const auto color = node.folder ? std::nullopt : icon_of(node.name).color;
        return color ? static_cast<int>(*color) - 1 : -1; // Plain has no color
    }
    case TabRole:
        return tabOf(node).tab;
    case ModifiedRole:
        return tabOf(node).modified;
    case ShownRole:
        return tabOf(node).shown;
    case MarkRole:
        return markOf(node);
    default:
        return {};
    }
}

QHash<int, QByteArray> FolderModel::roleNames() const {
    return {{NameRole, "name"},   {FolderRole, "folder"},     {OpenRole, "open"},
            {LevelRole, "level"}, {IconRole, "icon"},         {InkRole, "ink"},
            {TabRole, "tab"},     {ModifiedRole, "modified"}, {ShownRole, "shown"},
            {MarkRole, "mark"}};
}

FolderModel::TabState FolderModel::tabOf(const Node& node) const {
    const auto found = tabs_.find(node.path);
    return found != tabs_.end() ? found->second : TabState();
}

FolderModel::Mark FolderModel::markOf(const Node& node) const {
    const auto found = marks_.find(node.path);
    if (found != marks_.end()) {
        return found->second;
    }
    // Git names a new folder, and not each file in it.
    for (std::string above = parent_of(node.path); !above.empty(); above = parent_of(above)) {
        if (const auto folder = marks_.find(above + '/'); folder != marks_.end()) {
            return folder->second;
        }
    }
    if (const auto whole = marks_.find(node.path + '/'); whole != marks_.end()) {
        return whole->second;
    }
    const auto root = marks_.find("/"); // the folder of the window is new
    return root != marks_.end() ? root->second : NoMark;
}

void FolderModel::setTabs(std::map<std::string, TabState> tabs) {
    if (tabs == tabs_) {
        return;
    }
    tabs_ = std::move(tabs);
    if (!rows_.empty()) {
        Q_EMIT dataChanged(index(0, 0), index(count() - 1, 0), {TabRole, ModifiedRole, ShownRole});
    }
}

void FolderModel::setMarks(const std::map<std::string, Mark>& marks) {
    std::map<std::string, Mark> all = marks;
    for (const auto& [path, mark] : marks) {
        // An added or untracked file does not make its folder "changed", but a deleted one does.
        const std::string file = path.ends_with('/') ? path.substr(0, path.size() - 1) : path;
        for (std::string above = parent_of(file); !above.empty(); above = parent_of(above)) {
            Mark& folder = all[above];
            folder = std::max(folder, mark);
        }
    }
    if (all == marks_) {
        return;
    }
    marks_ = std::move(all);
    if (!rows_.empty()) {
        Q_EMIT dataChanged(index(0, 0), index(count() - 1, 0), {MarkRole});
    }
}

// ---------------------------------------------------------------- tree

std::string FolderModel::relative(const std::filesystem::path& file) const {
    const std::string path = file.lexically_normal().string();
    std::string root = root_.string();
    if (path == root) {
        return {};
    }
    if (!root.ends_with('/')) {
        root += '/';
    }
    return path.starts_with(root) ? path.substr(root.size()) : path;
}

FolderModel::Node* FolderModel::find(const std::string& path) const {
    Node* node = tree_.get();
    for (std::size_t begin = 0; !path.empty() && begin <= path.size();) {
        const std::size_t end = std::min(path.find('/', begin), path.size());
        const std::string_view name = std::string_view(path).substr(begin, end - begin);
        const auto child =
            std::ranges::find_if(node->children, [&](const std::shared_ptr<Node>& entry) {
                return entry->name == name;
            });
        if (child == node->children.end()) {
            return nullptr;
        }
        node = child->get();
        begin = end + 1;
    }
    return node;
}

void FolderModel::read(const std::string& path) {
    if (remotes_ != nullptr) {
        readRemote(path);
        return;
    }
    lists_.run([self = QPointer(this), path, folder = root_ / path] {
        auto entries = list_folder(folder);
        QMetaObject::invokeMethod(QCoreApplication::instance(),
                                  [self, path, entries = std::move(entries)] {
                                      if (self != nullptr) {
                                          self->show(path, entries);
                                      }
                                  });
    });
}

void FolderModel::show(const std::string& path,
                       const std::expected<std::vector<FolderEntry>, std::error_code>& entries) {
    Node* folder = find(path);
    if (folder == nullptr || !folder->open) {
        return;
    }
    if (path.empty()) {
        setProblem(entries ? QString() : QString::fromStdString(entries.error().message()));
    }
    std::vector<std::shared_ptr<Node>> children;
    std::vector<std::string> open;
    for (const FolderEntry& entry : entries ? *entries : std::vector<FolderEntry>()) {
        // One that was here before keeps its state.
        const auto same =
            std::ranges::find_if(folder->children, [&](const std::shared_ptr<Node>& node) {
                return node->name == entry.name && node->folder == entry.folder;
            });
        if (same != folder->children.end()) {
            children.push_back(*same);
            continue;
        }
        auto node = std::make_shared<Node>();
        node->name = entry.name;
        node->path = path.empty() ? entry.name : path + '/' + entry.name;
        node->folder = entry.folder;
        node->level = folder->level + 1;
        node->open = entry.folder && open_.contains(node->path);
        if (node->open) {
            open.push_back(node->path);
        }
        children.push_back(std::move(node));
    }
    folder->children = std::move(children);
    folder->read = true;
    updateRows();
    for (const std::string& next : open) {
        read(next);
    }
    watch();
    continueReveal();
}

void FolderModel::collect(const Node& node, std::vector<std::shared_ptr<Node>>& rows) const {
    for (const std::shared_ptr<Node>& child : node.children) {
        rows.push_back(child);
        if (child->open) {
            collect(*child, rows);
        }
    }
}

// Removes the rows that went away and adds the new ones. The others never change their order.
void FolderModel::updateRows() {
    std::vector<std::shared_ptr<Node>> now;
    collect(*tree_, now);
    const int before = count();
    const std::set<std::shared_ptr<Node>> wanted(now.begin(), now.end());
    for (std::size_t end = rows_.size(); end > 0;) {
        if (wanted.contains(rows_[end - 1])) {
            --end;
            continue;
        }
        std::size_t begin = end - 1;
        while (begin > 0 && !wanted.contains(rows_[begin - 1])) {
            --begin;
        }
        beginRemoveRows({}, static_cast<int>(begin), static_cast<int>(end) - 1);
        rows_.erase(rows_.begin() + static_cast<std::ptrdiff_t>(begin),
                    rows_.begin() + static_cast<std::ptrdiff_t>(end));
        endRemoveRows();
        end = begin;
    }
    for (std::size_t row = 0; row < now.size(); ++row) {
        if (row < rows_.size() && rows_[row] == now[row]) {
            continue;
        }
        std::size_t end = row + 1;
        while (end < now.size() && (row >= rows_.size() || now[end] != rows_[row])) {
            ++end;
        }
        beginInsertRows({}, static_cast<int>(row), static_cast<int>(end) - 1);
        rows_.insert(rows_.begin() + static_cast<std::ptrdiff_t>(row),
                     now.begin() + static_cast<std::ptrdiff_t>(row),
                     now.begin() + static_cast<std::ptrdiff_t>(end));
        endInsertRows();
        row = end - 1;
    }
    if (count() != before) {
        Q_EMIT countChanged();
    }
}

void FolderModel::setProblem(const QString& problem) {
    if (problem != std::exchange(problem_, problem)) {
        Q_EMIT problemChanged();
    }
}

void FolderModel::watch() {
    if (remotes_ != nullptr) {
        return; // A host does not tell what changes.
    }
    QStringList wanted{path()};
    for (const std::shared_ptr<Node>& node : rows_) {
        if (node->folder && node->open) {
            wanted.push_back(QString::fromStdString((root_ / node->path).string()));
        }
    }
    const QStringList watched = watcher_.directories();
    QStringList old;
    for (const QString& folder : watched) {
        if (!wanted.contains(folder)) {
            old.push_back(folder);
        }
    }
    for (const QString& folder : watched) {
        wanted.removeOne(folder);
    }
    if (!old.isEmpty()) {
        watcher_.removePaths(old);
    }
    if (!wanted.isEmpty()) {
        watcher_.addPaths(wanted);
    }
}

void FolderModel::refresh() {
    tells_ = true;
    if (waits_) {
        connectNow();
        return;
    }
    read({});
    for (const std::shared_ptr<Node>& node : rows_) {
        if (node->folder && node->open) {
            read(node->path);
        }
    }
    index_old_ = true;
}

std::filesystem::path FolderModel::fileAt(int row) const {
    return row >= 0 && row < count() ? root_ / rows_[static_cast<std::size_t>(row)]->path : root_;
}

int FolderModel::rowOf(const std::filesystem::path& file) const {
    const std::string path = relative(file);
    const auto found = std::ranges::find_if(
        rows_, [&](const std::shared_ptr<Node>& node) { return node->path == path; });
    return found != rows_.end() ? static_cast<int>(found - rows_.begin()) : -1;
}

bool FolderModel::isFolder(int row) const {
    return row >= 0 && row < count() && rows_[static_cast<std::size_t>(row)]->folder;
}

bool FolderModel::isOpen(int row) const {
    return isFolder(row) && rows_[static_cast<std::size_t>(row)]->open;
}

int FolderModel::parentOf(int row) const {
    if (row < 0 || row >= count()) {
        return -1;
    }
    const int level = rows_[static_cast<std::size_t>(row)]->level;
    do {
        --row;
    } while (row >= 0 && rows_[static_cast<std::size_t>(row)]->level >= level);
    return row;
}

void FolderModel::setOpen(int row, bool open) {
    if (!isFolder(row) || isOpen(row) == open) {
        return;
    }
    Node& node = *rows_[static_cast<std::size_t>(row)];
    node.open = open;
    if (open) {
        open_.insert(node.path);
        opened_ = node.path;
        read(node.path); // also if it was read before, because nothing watched it
    } else {
        open_.erase(node.path);
    }
    Q_EMIT dataChanged(index(row, 0), index(row, 0), {OpenRole});
    updateRows();
    watch();
    Q_EMIT openFoldersChanged();
}

std::vector<std::string> FolderModel::openFolders() const {
    return {open_.begin(), open_.end()};
}

void FolderModel::setOpenFolders(const std::vector<std::string>& paths) {
    open_.insert(paths.begin(), paths.end());
    for (int row = 0; row < count(); ++row) { // grows while folders open
        const std::string& path = rows_[static_cast<std::size_t>(row)]->path;
        if (open_.contains(path) && !isOpen(row)) {
            setOpen(row, true);
        }
    }
}

void FolderModel::reveal(const std::filesystem::path& file) {
    wanted_ = relative(file);
    continueReveal();
}

void FolderModel::continueReveal() {
    if (wanted_.empty()) {
        return;
    }
    for (std::size_t slash = wanted_.find('/'); slash != std::string::npos;
         slash = wanted_.find('/', slash + 1)) {
        const Node* folder = find(wanted_.substr(0, slash));
        if (folder == nullptr || !folder->folder) {
            return; // not read yet, or gone
        }
        if (!folder->open) {
            setOpen(rowOf(root_ / folder->path), true);
        }
    }
    if (const int row = rowOf(root_ / wanted_); row >= 0) {
        wanted_.clear();
        Q_EMIT revealed(row);
    }
}

// ---------------------------------------------------------------- host

QString FolderModel::host() const {
    const auto place = remote_place(root_);
    return place ? QString::fromStdString(place->host) : QString();
}

QString FolderModel::shownPath() const {
    return shown_path(root_);
}

void FolderModel::connectNow() {
    waits_ = false;
    connecting_ = true;
    problem_.clear();
    Q_EMIT problemChanged();
    read({});
    for (const std::shared_ptr<Node>& node : rows_) {
        if (node->folder && node->open) {
            read(node->path);
        }
    }
}

void FolderModel::cancelConnection() {
    if (connecting_) {
        remotes_->cancel(host().toStdString());
    }
}

void FolderModel::refreshIfConnected() {
    if (remotes_ != nullptr && !waits_ && !connecting_ &&
        remotes_->connected(host().toStdString())) {
        refresh();
        tells_ = false;
    }
}

void FolderModel::readRemote(const std::string& path) {
    remotes_->run(
        this, host().toStdString(),
        [folder = remote_place(root_ / path)->path](RemoteHost& each) { return each.list(folder); },
        [this, path](const RemoteResult<std::vector<FolderEntry>>& entries) {
            if (!entries) {
                remoteFailed(path, entries.error());
                return;
            }
            if (path.empty() && std::exchange(connecting_, false)) {
                Q_EMIT problemChanged();
            }
            tells_ = tells_ && !path.empty();
            opened_ = opened_ == path ? std::string() : opened_;
            show(path, *entries);
        });
}

void FolderModel::remoteFailed(const std::string& path, const RemoteError& error) {
    using Kind = RemoteError::Kind;
    const QString text = Remotes::explain(error, host());
    if (path.empty()) {
        const bool tells = std::exchange(tells_, false);
        connecting_ = false;
        if (error.kind == Kind::Cancelled && rows_.empty()) {
            waits_ = true;
        } else if (rows_.empty()) {
            problem_ = text;
            waits_ = error.kind != Kind::NoPermission && error.kind != Kind::NotFound;
        } else if (tells && error.kind != Kind::Cancelled) {
            Q_EMIT told(tr("“%1” could not be read").arg(name()), text);
        }
        Q_EMIT problemChanged();
        return;
    }
    // A folder that the host does not show stays closed. After a lost connection, it opens again.
    const bool by_user = std::exchange(opened_, {}) == path;
    Node* const node = find(path);
    if (node == nullptr || node->read) {
        return;
    }
    const auto row = std::ranges::find_if(
        rows_, [&](const std::shared_ptr<Node>& each) { return each.get() == node; });
    if (row != rows_.end() && node->open) {
        const std::set<std::string> open = open_;
        setOpen(static_cast<int>(row - rows_.begin()), false);
        if (error.kind != Kind::NoPermission && error.kind != Kind::NotFound) {
            open_ = open;
        }
    }
    if (by_user && error.kind != Kind::Cancelled) {
        Q_EMIT told(tr("“%1” could not be read").arg(QString::fromStdString(node->name)), text);
    }
}

// ---------------------------------------------------------------- index and search

std::shared_ptr<const FolderIndex> FolderModel::files() {
    if (index_old_ && !indexing_) {
        index_old_ = false;
        indexing_ = true;
        if (remotes_ != nullptr) {
            if (!remotes_->connected(host().toStdString())) {
                index_old_ = true; // The search alone does not connect.
                indexing_ = false;
                return index_;
            }
            remotes_->run(
                this, host().toStdString(),
                [path = remote_place(root_)->path, stop = stop_.get_token()](RemoteHost& each) {
                    return std::make_shared<const FolderIndex>(
                        each.index(path, most_files, stop).value_or(FolderIndex()));
                },
                [this](const std::shared_ptr<const FolderIndex>& index) { indexRead(index); });
            return index_;
        }
        indexer_.run([self = QPointer(this), root = root_, stop = stop_.get_token()] {
            auto index = std::make_shared<const FolderIndex>(index_folder(root, most_files, stop));
            QMetaObject::invokeMethod(QCoreApplication::instance(), [self, index] {
                if (self != nullptr) {
                    self->indexRead(index);
                }
            });
        });
    }
    return index_;
}

void FolderModel::indexRead(const std::shared_ptr<const FolderIndex>& index) {
    index_ = index;
    indexing_ = false;
    Q_EMIT indexChanged();
    if (!query_.isEmpty()) {
        findMatches();
    }
}

void FolderModel::search(const QString& query, int from) {
    query_ = query;
    search_from_ =
        from >= 0 && from < count() ? rows_[static_cast<std::size_t>(from)]->path : std::string();
    match_ = -1;
    files();
    findMatches();
}

void FolderModel::findMatches() {
    const std::string shown = match_ >= 0 ? matches_[static_cast<std::size_t>(match_)] : "";
    matches_.clear();
    int first = -1;
    int same = -1;
    if (index_ != nullptr && !query_.isEmpty()) {
        const QString wanted = folded(query_);
        bool reached = search_from_.empty();
        for (const FolderIndex::Entry& entry : index_->entries) {
            reached = reached || entry.path == search_from_;
            if (!folded(QString::fromStdString(name_in(entry.path))).contains(wanted)) {
                continue;
            }
            matches_.push_back(entry.path);
            if (reached && first < 0) {
                first = matches() - 1;
            }
            if (entry.path == shown) {
                same = matches() - 1;
            }
        }
    }
    if (matches_.empty()) {
        match_ = -1;
        Q_EMIT matchesChanged();
    } else if (same >= 0) {
        match_ = same;
        Q_EMIT matchesChanged();
    } else {
        match_ = std::max(first, 0);
        showMatch();
    }
}

void FolderModel::nextMatch(bool forward) {
    if (matches_.empty()) {
        if (!query_.isEmpty()) {
            search(query_, -1);
        }
        return;
    }
    match_ = (match_ + (forward ? 1 : matches() - 1)) % matches();
    showMatch();
}

void FolderModel::showMatch() {
    Q_EMIT matchesChanged();
    reveal(root_ / matches_[static_cast<std::size_t>(match_)]);
}

QString FolderModel::nameProblem(int folder, const QString& name, int renamed) const {
    if (name.trimmed().isEmpty()) {
        return tr("Type a name.");
    }
    if (name.contains(u'/') || name == "."_L1 || name == ".."_L1) {
        return tr("A name cannot be “%1”.").arg(name.contains(u'/') ? u"/"_s : name);
    }
    if (name.toUtf8().size() > 255) {
        return tr("This name is too long.");
    }
    const Node* node =
        folder < 0 ? tree_.get()
                   : (folder < count() ? rows_[static_cast<std::size_t>(folder)].get() : nullptr);
    if (node == nullptr) {
        return {};
    }
    const std::string wanted = name.toStdString();
    const bool exists =
        std::ranges::any_of(node->children, [&](const std::shared_ptr<Node>& child) {
            return child->name == wanted &&
                   (renamed < 0 || child != rows_[static_cast<std::size_t>(renamed)]);
        });
    return exists ? tr("“%1” exists already.").arg(name) : QString();
}

} // namespace ord
