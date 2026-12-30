// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "background.h"
#include "viewer.h"

#include "core/program/program.h"

#include <QAbstractListModel>

#include <memory>
#include <vector>

namespace ord {

// The symbols of a program or a library, in a table that sorts and filters
class SymbolModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the viewer")
    Q_PROPERTY(int count READ count NOTIFY changed FINAL)
    Q_PROPERTY(int sortColumn READ sortColumn NOTIFY changed FINAL)
    Q_PROPERTY(bool descending READ isDescending NOTIFY changed FINAL)
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY filterChanged FINAL)
    // 0 is all, and then in the order of Program::Scope
    Q_PROPERTY(int scope READ scope WRITE setScope NOTIFY filterChanged FINAL)

public:
    enum Role : std::uint16_t {
        NameRole = Qt::UserRole,
        KindRole,
        AddressRole,
        SizeRole,
        SelectedRole
    };
    enum Column : std::uint8_t { Name, Kind, Address, Size };
    Q_ENUM(Column)

    using QAbstractListModel::QAbstractListModel;

    void setProgram(std::shared_ptr<const Program> program);

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const { return static_cast<int>(rows_.size()); }
    int sortColumn() const { return sort_; }
    bool isDescending() const { return descending_; }
    QString filter() const { return filter_; }
    void setFilter(const QString& filter);
    int scope() const { return scope_; }
    void setScope(int scope);

    // The same column again turns the order around.
    Q_INVOKABLE void sortBy(int column);
    // `extend` selects from the last one to this, and `add` only changes this one.
    Q_INVOKABLE void select(int row, bool extend, bool add);
    void selectAll();
    // Of the selected symbols, one in each line
    QString selectedNames() const;
    const Program::Symbol* at(int row) const;

Q_SIGNALS:
    void changed();
    void filterChanged();

private:
    void update();

    std::shared_ptr<const Program> program_;
    std::vector<std::uint32_t> rows_; // in the order that shows
    std::vector<bool> selected_;      // for each row
    int anchor_ = 0;
    int sort_ = Name;
    bool descending_ = false;
    QString filter_;
    int scope_ = 0;
    Background background_;
};

class ProgramViewer : public Viewer {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the document")
    Q_PROPERTY(ord::SymbolModel* model READ model CONSTANT FINAL)
    Q_PROPERTY(bool ready READ isReady NOTIFY changed FINAL)
    Q_PROPERTY(QString type READ type NOTIFY changed FINAL) // "Library · ELF"
    Q_PROPERTY(QStringList processors READ processors NOTIFY changed FINAL)
    Q_PROPERTY(int processor READ processor WRITE setProcessor NOTIFY changed FINAL)
    Q_PROPERTY(QStringList libraries READ libraries NOTIFY changed FINAL)
    Q_PROPERTY(QString summary READ summary NOTIFY changed FINAL) // "1,200 symbols"
    // Why there is nothing internal, or empty
    Q_PROPERTY(QString missing READ missing NOTIFY changed FINAL)
    Q_PROPERTY(QString notice READ notice NOTIFY changed FINAL)

public:
    explicit ProgramViewer(std::filesystem::path file, QObject* parent = nullptr);

    QString page() const override { return QStringLiteral("ProgramPage.qml"); }
    QString switchName() const override { return tr("Symbols"); }
    bool run(CommandId command) override;
    void checkDisk() override;

    SymbolModel* model() { return &model_; }
    bool isReady() const { return program_ != nullptr; }
    QString type() const;
    QStringList processors() const;
    int processor() const { return program_ != nullptr ? static_cast<int>(program_->chosen) : 0; }
    void setProcessor(int processor);
    QStringList libraries() const;
    QString summary() const;
    QString missing() const;
    QString notice() const;

    Q_INVOKABLE void showBytes(int row);

Q_SIGNALS:
    void changed();
    void filterWanted(); // the keyboard goes to the filter

private:
    void open(std::size_t processor);

    std::filesystem::path file_;
    FileStamp stamp_;
    std::shared_ptr<const Program> program_;
    SymbolModel model_;
    Background background_;
};

} // namespace ord
