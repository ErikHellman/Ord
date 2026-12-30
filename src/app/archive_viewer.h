// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "background.h"
#include "viewer.h"

#include "core/archive.h"

#include <QAbstractListModel>

#include <vector>

namespace ord {

// The files of an archive, as the rows of a tree
class ArchiveModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the viewer")
    Q_PROPERTY(int count READ count NOTIFY countChanged FINAL)

public:
    enum Role : std::uint16_t {
        NameRole = Qt::UserRole,
        FolderRole,
        OpenRole,
        LevelRole,
        IconRole,
        InkRole, // an index in the syntax colors of the theme, or -1
        SizeRole,
        LinkRole
    };

    using QAbstractListModel::QAbstractListModel;

    // Folders that were open stay open.
    void setTree(ArchiveTree tree);

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const { return static_cast<int>(rows_.size()); }

    Q_INVOKABLE bool isFolder(int row) const;
    Q_INVOKABLE bool isOpen(int row) const;
    Q_INVOKABLE int parentOf(int row) const;
    // `all` also opens or closes the folders in it.
    Q_INVOKABLE void setOpen(int row, bool open, bool all = false);
    // From the top of the archive
    QString pathOf(int row) const;

Q_SIGNALS:
    void countChanged();

private:
    struct Row {
        std::int32_t node;
        int level;
    };
    bool isRow(int row) const { return row >= 0 && row < count(); }
    const ArchiveTree::Node& node(int row) const;
    std::string pathOfNode(std::int32_t node) const;
    void addRows(std::vector<Row>& rows, const std::vector<std::int32_t>& nodes, int level) const;

    ArchiveTree tree_;
    std::vector<bool> open_; // for each node
    std::vector<Row> rows_;
};

class ArchiveViewer : public Viewer {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the document")
    Q_PROPERTY(ord::ArchiveModel* model READ model CONSTANT FINAL)
    Q_PROPERTY(bool ready READ isReady NOTIFY changed FINAL)
    Q_PROPERTY(QString format READ format NOTIFY changed FINAL)
    Q_PROPERTY(QString summary READ summary NOTIFY changed FINAL) // "12 files"
    Q_PROPERTY(QString size READ size NOTIFY changed FINAL)       // unpacked
    // Empty if all is well
    Q_PROPERTY(QString notice READ notice NOTIFY changed FINAL)
    Q_PROPERTY(int row MEMBER row_ NOTIFY rowChanged FINAL) // the current one

public:
    explicit ArchiveViewer(std::filesystem::path file, QObject* parent = nullptr);

    QString page() const override { return QStringLiteral("ArchivePage.qml"); }
    bool run(CommandId command) override;
    void checkDisk() override;

    ArchiveModel* model() { return &model_; }
    bool isReady() const { return ready_; }
    QString format() const { return format_; }
    QString summary() const;
    QString size() const;
    QString notice() const { return notice_; }

Q_SIGNALS:
    void changed();
    void rowChanged();

private:
    void open();

    std::filesystem::path file_;
    FileStamp stamp_;
    ArchiveModel model_;
    bool ready_ = false;
    QString format_;
    QString notice_;
    std::uint64_t size_ = 0;
    std::size_t files_ = 0;
    int row_ = -1;
    Background background_;
};

} // namespace ord
