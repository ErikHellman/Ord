// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/csv.h"
#include "preview.h"

#include <QAbstractListModel>

#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace ord {

class TablePreview;

// The filter panel of one column. Each change applies at once. The list has the first values that
// the search finds.
class TableFilter : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the table")
    Q_PROPERTY(int column READ column CONSTANT FINAL)
    Q_PROPERTY(QString title READ title CONSTANT FINAL)
    Q_PROPERTY(QStringList conditions READ conditions CONSTANT FINAL)
    // A place in the list of the conditions. The first one is none.
    Q_PROPERTY(int condition READ condition WRITE setCondition NOTIFY changed FINAL)
    // How many values the condition needs
    Q_PROPERTY(int fields READ fields NOTIFY changed FINAL)
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY changed FINAL)
    Q_PROPERTY(QString to READ to WRITE setTo NOTIFY changed FINAL)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY changed FINAL)
    Q_PROPERTY(bool filters READ filters NOTIFY changed FINAL)
    Q_PROPERTY(int order READ order NOTIFY changed FINAL) // 1 up, -1 down, or 0
    Q_PROPERTY(QString more READ more NOTIFY valuesChanged FINAL)

public:
    enum Role : std::uint16_t { ValueRole = Qt::UserRole, RowsRole, ShownRole };
    static constexpr std::size_t most_values = 1000;

    TableFilter(TablePreview* table, std::size_t column);
    ~TableFilter() override;

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int column() const { return static_cast<int>(column_); }
    QString title() const;
    static QStringList conditions();
    int condition() const;
    void setCondition(int condition);
    int fields() const;
    QString text() const { return text_; }
    void setText(const QString& text);
    QString to() const { return to_; }
    void setTo(const QString& to);
    QString search() const { return search_; }
    void setSearch(const QString& search);
    bool filters() const;
    int order() const;
    QString more() const;

    Q_INVOKABLE void toggle(int row);
    // Of the values that the search shows, also those that the list has no place for
    Q_INVOKABLE void setAll(bool shown);
    Q_INVOKABLE void clear();
    Q_INVOKABLE void sortBy(bool descending);
    void load(); // the values of the rows that pass the other filters

Q_SIGNALS:
    void changed();
    void valuesChanged();

private:
    CsvFilter filter() const;
    void apply(const CsvFilter& filter);
    void find();

    TablePreview* table_;
    std::size_t column_;
    QString text_;
    QString to_;
    QString search_;
    std::vector<CsvValue> values_;
    std::vector<std::size_t> found_;
    std::size_t matches_ = 0;
    std::stop_source stop_;
    std::shared_ptr<std::uint64_t> newest_ = std::make_shared<std::uint64_t>(0);
    Worker worker_;
};

// A CSV text as a table. The text never changes by it.
class TablePreview : public Preview {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the document")
    Q_PROPERTY(bool ready READ isReady NOTIFY changed FINAL)
    // "499 of 1,204 rows"
    Q_PROPERTY(QString rowsText READ rowsText NOTIFY changed FINAL)
    Q_PROPERTY(bool filtered READ isFiltered NOTIFY changed FINAL)
    Q_PROPERTY(bool noneFound READ noneFound NOTIFY changed FINAL)
    Q_PROPERTY(QString separatorName READ separatorName NOTIFY changed FINAL)
    Q_PROPERTY(QString notice READ notice NOTIFY changed FINAL)
    Q_PROPERTY(ord::TableFilter* filter READ filter NOTIFY filterChanged FINAL)
    // For bindings that ask about a column
    Q_PROPERTY(int revision READ revision NOTIFY changed FINAL)

public:
    using Preview::Preview;
    ~TablePreview() override;

    QString page() const override { return QStringLiteral("TablePage.qml"); }
    bool run(CommandId command) override;

    const std::shared_ptr<const CsvTable>& table() const { return table_; }
    const std::vector<std::uint32_t>& rows() const { return rows_; } // in their order
    bool isReady() const { return table_ != nullptr; }
    int revision() const { return revision_; }
    QString rowsText() const;
    bool isFiltered() const;
    bool noneFound() const { return isFiltered() && rows_.empty(); }
    QString separatorName() const;
    QString notice() const;
    TableFilter* filter() const { return filter_.get(); }

    // "preview-separator", where the last choice is the header, and "preview-row"
    QVariantList choices(const QString& menu) const override;
    void choose(const QString& menu, int index) override;
    void chooseSeparator(int index);

    const std::optional<CsvOrder>& order() const { return order_; }
    void setOrder(const std::optional<CsvOrder>& order);
    // Up, down, and then the order of the file
    Q_INVOKABLE void sortNext(int column);
    const std::map<std::size_t, CsvFilter>& filters() const { return filters_; }
    void setFilter(std::size_t column, const CsvFilter& filter);
    Q_INVOKABLE void clearFilters();
    Q_INVOKABLE void openFilter(int column);
    Q_INVOKABLE void closeFilter();
    // For the header
    Q_INVOKABLE QString nameOf(int column) const;
    Q_INVOKABLE bool isNumber(int column) const;
    Q_INVOKABLE bool isFilteredBy(int column) const;
    Q_INVOKABLE int orderOf(int column) const; // 1 up, -1 down, or 0

    // Of rows of the table, not of the places where they show
    bool isSelected(std::uint32_t row) const { return row < selected_.size() && selected_[row]; }
    std::size_t selectedCount() const { return selected_count_; }
    void select(std::uint32_t row, bool on);
    void selectNone();
    void copyRows() const;
    void copyCell() const; // below the last right-click
    void setMenuCell(std::uint32_t row, std::optional<std::size_t> column) {
        menu_row_ = row;
        menu_column_ = column;
    }
    QString spokenRow(std::uint32_t row) const; // with the names of the columns
    static std::string fold(std::string_view text);

    // Of the view, which can come and go. In places of rows, and in pixels
    double scroll_row = 0;
    double scroll_x = 0;
    std::map<std::size_t, double> widths; // that the user has chosen, for the usual text size

Q_SIGNALS:
    void changed();
    void filterChanged();
    void selectionChanged();
    void columnsChanged(); // so their widths are found again

protected:
    void render(const Text& text) override;

private:
    void refresh();

    Text text_;
    bool outdated_ = true; // the table is not of this text and these choices
    std::shared_ptr<const CsvTable> table_;
    std::vector<std::uint32_t> rows_;
    int revision_ = 0;
    std::optional<char> separator_; // if the user has chosen one
    bool header_ = true;
    std::optional<CsvOrder> order_;
    std::map<std::size_t, CsvFilter> filters_;
    std::unique_ptr<TableFilter> filter_;
    std::vector<bool> selected_;
    std::size_t selected_count_ = 0;
    std::uint32_t menu_row_ = 0;
    std::optional<std::size_t> menu_column_;
};

} // namespace ord
