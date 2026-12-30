// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "table_preview.h"

#include "document.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QLocale>

#include <algorithm>
#include <array>
#include <utility>

namespace ord {

using namespace Qt::StringLiterals;

namespace {

constexpr std::array separator_choices{',', ';', '\t', '|'};
constexpr std::size_t most_copied = 50'000'000;

// Case, accents and forms such as full width letters are the same.
QString folded(const QString& text) {
    QString result;
    const QString parts = text.normalized(QString::NormalizationForm_KD);
    result.reserve(parts.size());
    for (const QChar c : parts) {
        if (c.category() != QChar::Mark_NonSpacing) {
            result += c;
        }
    }
    return result.toCaseFolded();
}

QString number_text(std::size_t number) {
    return QLocale().toString(qulonglong{number});
}

} // namespace

// ---------------------------------------------------------------- filter panel

TableFilter::TableFilter(TablePreview* table, std::size_t column) : table_(table), column_(column) {
    const CsvFilter now = filter();
    const char decimal = table->table()->decimal(column);
    const auto shown = [decimal](const std::optional<double>& number) {
        return number ? QString::number(*number, 'g', 15).replace(u'.', QLatin1Char(decimal))
                      : QString();
    };
    text_ = now.number ? shown(now.number) : QString::fromStdString(now.text);
    to_ = shown(now.to);
    load();
}

TableFilter::~TableFilter() {
    stop_.request_stop();
    ++*newest_;
}

CsvFilter TableFilter::filter() const {
    const auto found = table_->filters().find(column_);
    return found != table_->filters().end() ? found->second : CsvFilter{};
}

void TableFilter::apply(const CsvFilter& filter) {
    table_->setFilter(column_, filter);
    Q_EMIT changed();
}

QString TableFilter::title() const {
    return table_->nameOf(column());
}

QStringList TableFilter::conditions() {
    return {tr("No condition"),
            tr("Contains"),
            tr("Does not contain"),
            tr("Is"),
            tr("Starts with"),
            tr("Ends with"),
            u"="_s,
            u"≠"_s,
            u"<"_s,
            u"≤"_s,
            u">"_s,
            u"≥"_s,
            tr("Between"),
            tr("Is empty"),
            tr("Is not empty")};
}

int TableFilter::condition() const {
    return static_cast<int>(filter().condition);
}

int TableFilter::fields() const {
    using enum CsvFilter::Condition;
    const CsvFilter::Condition now = filter().condition;
    return now == None || now == Empty || now == NotEmpty ? 0 : now == Between ? 2 : 1;
}

void TableFilter::setCondition(int condition) {
    CsvFilter now = filter();
    if (condition < 0 || condition > static_cast<int>(CsvFilter::Condition::NotEmpty) ||
        condition == static_cast<int>(now.condition)) {
        return;
    }
    now.condition = static_cast<CsvFilter::Condition>(condition);
    now.text = text_.toStdString();
    const char decimal = table_->table()->decimal(column_);
    now.number = parse_number(now.text, decimal);
    now.to = parse_number(to_.toStdString(), decimal);
    apply(now);
}

void TableFilter::setText(const QString& text) {
    if (text != text_) {
        text_ = text;
        CsvFilter now = filter();
        now.text = text.toStdString();
        now.number = parse_number(now.text, table_->table()->decimal(column_));
        apply(now);
    }
}

void TableFilter::setTo(const QString& to) {
    if (to != to_) {
        to_ = to;
        CsvFilter now = filter();
        now.to = parse_number(to.toStdString(), table_->table()->decimal(column_));
        apply(now);
    }
}

void TableFilter::setSearch(const QString& search) {
    if (search != search_) {
        search_ = search;
        find();
        Q_EMIT changed();
    }
}

bool TableFilter::filters() const {
    return filter().is_on();
}

int TableFilter::order() const {
    return table_->orderOf(column());
}

void TableFilter::sortBy(bool descending) {
    table_->setOrder(CsvOrder{.column = column_, .descending = descending});
    Q_EMIT changed();
}

void TableFilter::clear() {
    text_.clear();
    to_.clear();
    apply({});
    if (!found_.empty()) {
        Q_EMIT dataChanged(index(0), index(rowCount() - 1), {ShownRole});
    }
}

void TableFilter::load() {
    stop_.request_stop();
    stop_ = {};
    const std::uint64_t mine = ++*newest_;
    worker_.run([self = QPointer(this), newest = newest_, mine, table = table_->table(),
                 column = column_, filters = table_->filters(), stop = stop_.get_token()] {
        auto values = std::make_shared<std::vector<CsvValue>>(
            csv_values(*table, column, filters, TablePreview::fold, stop));
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, newest, mine, values] {
            if (self != nullptr && *newest == mine) {
                self->values_ = std::move(*values);
                self->find();
            }
        });
    });
}

void TableFilter::find() {
    beginResetModel();
    found_.clear();
    matches_ = 0;
    const std::string wanted = TablePreview::fold(search_.toStdString());
    for (std::size_t i = 0; i < values_.size(); ++i) {
        if (wanted.empty() || TablePreview::fold(values_[i].value).contains(wanted)) {
            ++matches_;
            if (found_.size() < most_values) {
                found_.push_back(i);
            }
        }
    }
    endResetModel();
    Q_EMIT valuesChanged();
}

QString TableFilter::more() const {
    return matches_ > found_.size() ? tr("The first %1 of %2 values")
                                          .arg(number_text(found_.size()), number_text(matches_))
                                    : QString();
}

int TableFilter::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(found_.size());
}

QVariant TableFilter::data(const QModelIndex& index, int role) const {
    if (!checkIndex(index, CheckIndexOption::IndexIsValid)) {
        return {};
    }
    const CsvValue& value = values_[found_[static_cast<std::size_t>(index.row())]];
    switch (role) {
    case ValueRole:
        return value.value.empty() ? tr("(empty)")
                                   : QString::fromStdString(value.value).left(200).simplified();
    case RowsRole:
        return number_text(value.rows);
    case ShownRole:
        return !filter().hidden.contains(value.value);
    default:
        return {};
    }
}

QHash<int, QByteArray> TableFilter::roleNames() const {
    return {{ValueRole, "value"}, {RowsRole, "rows"}, {ShownRole, "shown"}};
}

void TableFilter::toggle(int row) {
    if (row < 0 || row >= rowCount()) {
        return;
    }
    CsvFilter now = filter();
    const std::string& value = values_[found_[static_cast<std::size_t>(row)]].value;
    if (now.hidden.erase(value) == 0) {
        now.hidden.insert(value);
    }
    apply(now);
    Q_EMIT dataChanged(index(row), index(row), {ShownRole});
}

void TableFilter::setAll(bool shown) {
    CsvFilter now = filter();
    const std::string wanted = TablePreview::fold(search_.toStdString());
    for (const CsvValue& value : values_) {
        if (wanted.empty() || TablePreview::fold(value.value).contains(wanted)) {
            if (shown) {
                now.hidden.erase(value.value);
            } else {
                now.hidden.insert(value.value);
            }
        }
    }
    apply(now);
    if (!found_.empty()) {
        Q_EMIT dataChanged(index(0), index(rowCount() - 1), {ShownRole});
    }
}

// ---------------------------------------------------------------- table

TablePreview::~TablePreview() = default;

std::string TablePreview::fold(std::string_view text) {
    std::string result(text);
    for (char& c : result) {
        if (static_cast<unsigned char>(c) >= 0x80) {
            return folded(QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())))
                .toStdString();
        }
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c + ('a' - 'A'));
        }
    }
    return result;
}

bool TablePreview::run(CommandId command) {
    switch (command) {
    case CommandId::Copy:
        copyRows();
        return true;
    case CommandId::SelectAll:
        for (const std::uint32_t row : rows_) {
            select(row, true);
        }
        Q_EMIT selectionChanged();
        return true;
    default:
        return Preview::run(command);
    }
}

void TablePreview::render(const Text& text) {
    text_ = text;
    outdated_ = true;
    refresh();
}

void TablePreview::refresh() {
    struct Result {
        std::shared_ptr<const CsvTable> table;
        std::vector<std::uint32_t> rows;
    };
    inBackground(
        [text = text_, before = outdated_ ? nullptr : table_, separator = separator_,
         header = header_, order = order_,
         filters = filters_](const std::function<bool()>& /*stopped*/) {
            Result result{.table = before, .rows = {}};
            if (result.table == nullptr) {
                std::string all = text.str();
                const char found = separator.value_or(CsvTable::detect_separator(all));
                result.table = CsvTable::read(std::move(all), found, header);
            }
            result.rows = csv_rows(*result.table, filters, order, fold);
            return result;
        },
        [this](Result&& result) {
            const bool new_table = outdated_;
            const bool new_columns = table_ == nullptr ||
                                     table_->columns() != result.table->columns() ||
                                     table_->separator() != result.table->separator();
            outdated_ = false;
            table_ = std::move(result.table);
            rows_ = std::move(result.rows);
            ++revision_;
            if (new_table) {
                selected_.assign(table_->rows(), false);
                selected_count_ = 0;
            } else if (selected_count_ > 0) { // a row that a filter hides is not selected
                std::vector<bool> kept(selected_.size(), false);
                selected_count_ = 0;
                for (const std::uint32_t row : rows_) {
                    if (selected_[row]) {
                        kept[row] = true;
                        ++selected_count_;
                    }
                }
                selected_ = std::move(kept);
            }
            if (new_columns) {
                Q_EMIT columnsChanged();
            }
            Q_EMIT changed();
            Q_EMIT selectionChanged();
        });
}

QString TablePreview::rowsText() const {
    if (table_ == nullptr) {
        return {};
    }
    if (isFiltered()) {
        return tr("%1 of %2 rows").arg(number_text(rows_.size()), number_text(table_->rows()));
    }
    return table_->rows() == 1 ? tr("1 row") : tr("%1 rows").arg(number_text(table_->rows()));
}

bool TablePreview::isFiltered() const {
    return std::ranges::any_of(filters_, [](const auto& filter) { return filter.second.is_on(); });
}

QString TablePreview::separatorName() const {
    switch (table_ != nullptr ? table_->separator() : ',') {
    case ';':
        return tr("Semicolon");
    case '\t':
        return tr("Tab");
    case '|':
        return tr("Bar |");
    default:
        return tr("Comma");
    }
}

QVariantList TablePreview::choices(const QString& menu) const {
    if (menu == "preview-row"_L1) {
        return {QVariantMap{{u"label"_s, selected_count_ > 1 ? tr("Copy Rows") : tr("Copy Row")},
                            {u"checked"_s, false}},
                QVariantMap{{u"label"_s, tr("Copy Cell")}, {u"checked"_s, false}}};
    }
    const char now = table_ != nullptr ? table_->separator() : ',';
    const std::array names{tr("Comma"), tr("Semicolon"), tr("Tab"), tr("Bar |")};
    QVariantList all;
    for (std::size_t i = 0; i < names.size(); ++i) {
        all.push_back(
            QVariantMap{{u"label"_s, names.at(i)}, {u"checked"_s, separator_choices.at(i) == now}});
    }
    all.push_back(QVariantMap{{u"label"_s, tr("First Row Is Header")}, {u"checked"_s, header_}});
    return all;
}

void TablePreview::choose(const QString& menu, int index) {
    if (menu == "preview-separator"_L1) {
        chooseSeparator(index);
    } else if (index == 0) {
        copyRows();
    } else {
        copyCell();
    }
}

QString TablePreview::spokenRow(std::uint32_t row) const {
    constexpr std::size_t most_columns = 50;
    QStringList cells;
    for (std::size_t i = 0; i < std::min(table_->columns(), most_columns); ++i) {
        const std::string cell = table_->cell(row, i);
        if (!cell.empty()) {
            cells.push_back(
                tr("%1: %2").arg(nameOf(static_cast<int>(i)), QString::fromStdString(cell)));
        }
    }
    return cells.isEmpty() ? tr("Empty row") : cells.join(QStringLiteral(", "));
}

void TablePreview::copyCell() const {
    if (table_ != nullptr && menu_column_ && menu_row_ < table_->rows()) {
        QGuiApplication::clipboard()->setText(
            QString::fromStdString(table_->cell(menu_row_, *menu_column_)));
    }
}

void TablePreview::chooseSeparator(int index) {
    if (std::cmp_less(index, separator_choices.size())) {
        separator_ = separator_choices.at(static_cast<std::size_t>(index));
        widths.clear();
    } else {
        header_ = !header_;
    }
    closeFilter();
    order_.reset();
    filters_.clear();
    outdated_ = true;
    refresh();
}

QString TablePreview::notice() const {
    if (table_ == nullptr) {
        return {};
    }
    if (const auto line = table_->open_quote()) {
        return tr("The quote in line %1 never closes, so it shows as plain text.")
            .arg(number_text(*line + 1));
    }
    if (table_->has_more_columns()) {
        return tr("Only the first %1 columns show.").arg(number_text(CsvTable::most_columns));
    }
    return {};
}

void TablePreview::setOrder(const std::optional<CsvOrder>& order) {
    if (order != order_) {
        order_ = order;
        refresh();
    }
}

void TablePreview::sortNext(int column) {
    const int now = orderOf(column);
    setOrder(now < 0 ? std::nullopt
                     : std::optional(CsvOrder{.column = static_cast<std::size_t>(column),
                                              .descending = now > 0}));
}

void TablePreview::setFilter(std::size_t column, const CsvFilter& filter) {
    if (filter == CsvFilter{}) {
        filters_.erase(column);
    } else {
        filters_[column] = filter;
    }
    refresh();
}

void TablePreview::clearFilters() {
    closeFilter();
    filters_.clear();
    refresh();
}

void TablePreview::openFilter(int column) {
    if (table_ != nullptr && column >= 0 && std::cmp_less(column, table_->columns())) {
        filter_ = std::make_unique<TableFilter>(this, static_cast<std::size_t>(column));
        Q_EMIT filterChanged();
    }
}

void TablePreview::closeFilter() {
    if (filter_ != nullptr) {
        const std::unique_ptr<TableFilter> before = std::move(filter_);
        Q_EMIT filterChanged();
    }
}

QString TablePreview::nameOf(int column) const {
    if (table_ == nullptr || column < 0) {
        return {};
    }
    const std::string name = table_->name(static_cast<std::size_t>(column));
    return name.empty() ? tr("Column %1").arg(column + 1)
                        : QString::fromStdString(name).simplified();
}

bool TablePreview::isNumber(int column) const {
    return table_ != nullptr && std::cmp_less(column, table_->columns()) &&
           table_->is_number(static_cast<std::size_t>(column));
}

bool TablePreview::isFilteredBy(int column) const {
    const auto found = filters_.find(static_cast<std::size_t>(column));
    return found != filters_.end() && found->second.is_on();
}

int TablePreview::orderOf(int column) const {
    return !order_ || std::cmp_not_equal(order_->column, column) ? 0 : order_->descending ? -1 : 1;
}

void TablePreview::select(std::uint32_t row, bool on) {
    if (row < selected_.size() && selected_[row] != on) {
        selected_[row] = on;
        selected_count_ += on ? 1 : static_cast<std::size_t>(-1);
    }
}

void TablePreview::selectNone() {
    std::ranges::fill(selected_, false);
    selected_count_ = 0;
}

// With tabs between the cells, for a spreadsheet
void TablePreview::copyRows() const {
    if (table_ == nullptr || selected_count_ == 0) {
        return;
    }
    std::string all;
    for (const std::uint32_t row : rows_) {
        if (!isSelected(row)) {
            continue;
        }
        if (!all.empty()) {
            all += '\n';
        }
        for (std::size_t column = 0; column < table_->columns(); ++column) {
            std::string cell = table_->cell(row, column);
            if (cell.find_first_of("\t\n\"") != std::string::npos) {
                std::string quoted = "\"";
                for (const char c : cell) {
                    quoted += c;
                    if (c == '"') {
                        quoted += c;
                    }
                }
                cell = quoted + '"';
            }
            all += (column > 0 ? "\t" : "") + cell;
        }
        if (all.size() > most_copied) {
            break;
        }
    }
    QGuiApplication::clipboard()->setText(QString::fromStdString(all));
}

} // namespace ord
