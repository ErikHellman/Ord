// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "archive_viewer.h"

#include "file_icon.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QLocale>

#include <algorithm>
#include <ranges>
#include <set>

namespace ord {

namespace {

QString size_text(std::uint64_t size) {
    return QLocale().formattedDataSize(static_cast<qint64>(size), 1, QLocale::DataSizeSIFormat);
}

} // namespace

// ---------------------------------------------------------------- model

const ArchiveTree::Node& ArchiveModel::node(int row) const {
    return tree_.nodes[static_cast<std::size_t>(rows_[static_cast<std::size_t>(row)].node)];
}

std::string ArchiveModel::pathOfNode(std::int32_t node) const {
    std::string path;
    while (node >= 0) {
        const ArchiveTree::Node& now = tree_.nodes[static_cast<std::size_t>(node)];
        path.insert(0, now.name + (path.empty() ? "" : "/"));
        node = now.parent;
    }
    return path;
}

QString ArchiveModel::pathOf(int row) const {
    return isRow(row)
               ? QString::fromStdString(pathOfNode(rows_[static_cast<std::size_t>(row)].node))
               : QString();
}

void ArchiveModel::addRows(std::vector<Row>& rows, const std::vector<std::int32_t>& nodes,
                           int level) const {
    for (const std::int32_t each : nodes) {
        rows.push_back({.node = each, .level = level});
        const auto i = static_cast<std::size_t>(each);
        if (open_[i]) {
            addRows(rows, tree_.nodes[i].children, level + 1);
        }
    }
}

void ArchiveModel::setTree(ArchiveTree tree) {
    std::set<std::string> before;
    for (std::size_t i = 0; i < open_.size(); ++i) {
        if (open_[i]) {
            before.insert(pathOfNode(static_cast<std::int32_t>(i)));
        }
    }
    beginResetModel();
    const bool first = tree_.nodes.empty();
    tree_ = std::move(tree);
    open_.assign(tree_.nodes.size(), false);
    if (!before.empty()) {
        for (std::size_t i = 0; i < open_.size(); ++i) {
            open_[i] =
                tree_.nodes[i].folder && before.contains(pathOfNode(static_cast<std::int32_t>(i)));
        }
    }
    // Often all files are in one folder.
    const std::vector<std::int32_t>* level = &tree_.top;
    while (first && level->size() == 1 &&
           tree_.nodes[static_cast<std::size_t>(level->front())].folder) {
        open_[static_cast<std::size_t>(level->front())] = true;
        level = &tree_.nodes[static_cast<std::size_t>(level->front())].children;
    }
    rows_.clear();
    addRows(rows_, tree_.top, 0);
    endResetModel();
    Q_EMIT countChanged();
}

int ArchiveModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : count();
}

QHash<int, QByteArray> ArchiveModel::roleNames() const {
    return {{NameRole, "name"}, {FolderRole, "folder"}, {OpenRole, "open"}, {LevelRole, "level"},
            {IconRole, "icon"}, {InkRole, "ink"},       {SizeRole, "size"}, {LinkRole, "link"}};
}

QVariant ArchiveModel::data(const QModelIndex& index, int role) const {
    if (!checkIndex(index, CheckIndexOption::IndexIsValid)) {
        return {};
    }
    const ArchiveTree::Node& now = node(index.row());
    switch (role) {
    case NameRole:
        return QString::fromStdString(now.name);
    case FolderRole:
        return now.folder;
    case OpenRole:
        return isOpen(index.row());
    case LevelRole:
        return rows_[static_cast<std::size_t>(index.row())].level;
    case IconRole:
        return now.folder ? QStringLiteral("folder") : QString(icon_of(now.name).shape);
    case InkRole: {
        const auto color = now.folder ? std::nullopt : icon_of(now.name).color;
        return color ? static_cast<int>(*color) - 1 : -1; // Plain has no color
    }
    case SizeRole:
        return size_text(now.size);
    case LinkRole:
        return now.link;
    default:
        return {};
    }
}

bool ArchiveModel::isFolder(int row) const {
    return isRow(row) && node(row).folder;
}

bool ArchiveModel::isOpen(int row) const {
    return isRow(row) && open_[static_cast<std::size_t>(rows_[static_cast<std::size_t>(row)].node)];
}

int ArchiveModel::parentOf(int row) const {
    if (!isRow(row)) {
        return -1;
    }
    const int level = rows_[static_cast<std::size_t>(row)].level;
    int parent = row - 1;
    while (parent >= 0 && rows_[static_cast<std::size_t>(parent)].level >= level) {
        --parent;
    }
    return parent;
}

void ArchiveModel::setOpen(int row, bool open, bool all) {
    if (!isFolder(row) || (isOpen(row) == open && !all)) {
        return;
    }
    const auto [folder, level] = rows_[static_cast<std::size_t>(row)];
    const auto begin = rows_.begin() + row + 1;
    const auto end = std::ranges::find_if(begin, rows_.end(),
                                          [&](const Row& each) { return each.level <= level; });
    if (begin != end) {
        beginRemoveRows({}, row + 1, static_cast<int>(end - rows_.begin()) - 1);
        rows_.erase(begin, end);
        endRemoveRows();
    }
    open_[static_cast<std::size_t>(folder)] = open;
    if (all) {
        std::vector<std::int32_t> waiting{folder};
        while (!waiting.empty()) {
            const std::int32_t now = waiting.back();
            waiting.pop_back();
            for (const std::int32_t child : tree_.nodes[static_cast<std::size_t>(now)].children) {
                if (tree_.nodes[static_cast<std::size_t>(child)].folder) {
                    open_[static_cast<std::size_t>(child)] = open;
                    waiting.push_back(child);
                }
            }
        }
    }
    if (open) {
        std::vector<Row> rows;
        addRows(rows, tree_.nodes[static_cast<std::size_t>(folder)].children, level + 1);
        if (!rows.empty()) {
            beginInsertRows({}, row + 1, row + static_cast<int>(rows.size()));
            rows_.insert(rows_.begin() + row + 1, rows.begin(), rows.end());
            endInsertRows();
        }
    }
    Q_EMIT dataChanged(index(row), index(row), {OpenRole});
    Q_EMIT countChanged();
}

// ---------------------------------------------------------------- viewer

ArchiveViewer::ArchiveViewer(std::filesystem::path file, QObject* parent)
    : Viewer(parent), file_(std::move(file)) {
    open();
}

void ArchiveViewer::open() {
    stamp_ = stamp_of(file_);
    background_.run(
        this, [file = file_](const std::stop_token& stop) { return read_archive(file, stop); },
        [this](std::expected<ArchiveTree, ArchiveError> tree) {
            if (!tree) {
                Q_EMIT failed(tree.error() == ArchiveError::NoLibrary
                                  ? tr("Ord needs libarchive to show an archive.")
                                  : QString());
                return;
            }
            format_ = QString::fromStdString(tree->format);
            size_ = tree->size;
            files_ = tree->files;
            notice_ = !tree->problem.empty()
                          ? tr("This archive is damaged. The files before the damage show here.")
                      : tree->more      ? tr("Only the first %1 files show here.")
                                              .arg(QLocale().toString(qulonglong{files_}))
                      : tree->encrypted ? tr("Some files in this archive need a password.")
                                        : QString();
            model_.setTree(std::move(*tree));
            ready_ = true;
            Q_EMIT changed();
        });
}

void ArchiveViewer::checkDisk() {
    const FileStamp now = stamp_of(file_);
    if (now != FileStamp{} && now != stamp_) {
        open();
    }
}

bool ArchiveViewer::run(CommandId command) {
    if (command == CommandId::Copy) {
        if (const QString path = model_.pathOf(row_); !path.isEmpty()) {
            QGuiApplication::clipboard()->setText(path);
        }
        return true;
    }
    return Viewer::run(command);
}

QString ArchiveViewer::summary() const {
    return files_ == 1 ? tr("1 file") : tr("%1 files").arg(QLocale().toString(qulonglong{files_}));
}

QString ArchiveViewer::size() const {
    return size_text(size_);
}

} // namespace ord
