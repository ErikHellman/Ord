// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "program_viewer.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QLocale>

#include <algorithm>
#include <compare>
#include <numeric>
#include <ranges>

namespace ord {

namespace {

QString text_of(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

char lower(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c;
}

std::strong_ordering compare(std::string_view a, std::string_view b) {
    const auto [x, y] = std::ranges::mismatch(a, b, {}, lower, lower);
    if (x == a.end() || y == b.end()) {
        return x != a.end()   ? std::strong_ordering::greater
               : y != b.end() ? std::strong_ordering::less
                              : std::strong_ordering::equal;
    }
    return static_cast<unsigned char>(lower(*x)) <=> static_cast<unsigned char>(lower(*y));
}

bool contains(std::string_view text, std::string_view lower_part) {
    return lower_part.empty() || !std::ranges::search(text, lower_part, {}, lower).empty();
}

struct Query {
    std::string filter; // in lower case
    int scope;
    int sort;
    bool descending;
};

std::vector<std::uint32_t> rows_for(const Program& program, const Query& query,
                                    const std::stop_token& stop) {
    std::vector<std::uint32_t> rows;
    for (std::size_t i = 0; i < program.symbols.size(); ++i) {
        if (i % 4096 == 0 && stop.stop_requested()) {
            return {};
        }
        const Program::Symbol& symbol = program.symbols[i];
        if ((query.scope == 0 || static_cast<int>(symbol.scope) == query.scope - 1) &&
            (contains(program.text(symbol.name), query.filter) ||
             contains(program.text(symbol.raw), query.filter))) {
            rows.push_back(static_cast<std::uint32_t>(i));
        }
    }
    const auto order = [&](std::uint32_t a, std::uint32_t b) {
        const Program::Symbol& x = program.symbols[a];
        const Program::Symbol& y = program.symbols[b];
        // Without a value they are at the end in both directions.
        const auto by = [&](std::uint64_t left, std::uint64_t right) {
            if (left == Program::none || right == Program::none) {
                const bool left_last = left == Program::none;
                const bool right_last = right == Program::none;
                return query.descending ? right_last <=> left_last : left_last <=> right_last;
            }
            return left <=> right;
        };
        std::strong_ordering result = std::strong_ordering::equal;
        switch (query.sort) {
        case SymbolModel::Kind:
            result = std::pair(x.kind, x.scope) <=> std::pair(y.kind, y.scope);
            break;
        case SymbolModel::Address:
            result = by(x.address, y.address);
            break;
        case SymbolModel::Size:
            result = by(x.size, y.size);
            break;
        default:
            result = compare(program.text(x.name), program.text(y.name));
        }
        return query.descending ? std::is_gt(result) : std::is_lt(result);
    };
    std::ranges::stable_sort(rows, order);
    return rows;
}

} // namespace

// ---------------------------------------------------------------- model

void SymbolModel::setProgram(std::shared_ptr<const Program> program) {
    program_ = std::move(program);
    update();
}

void SymbolModel::update() {
    if (program_ == nullptr) {
        return;
    }
    Query query{
        .filter = filter_.toStdString(), .scope = scope_, .sort = sort_, .descending = descending_};
    std::ranges::transform(query.filter, query.filter.begin(), lower);
    background_.run(
        this,
        [program = program_, query](const std::stop_token& stop) {
            return std::pair(program, rows_for(*program, query, stop));
        },
        [this](std::pair<std::shared_ptr<const Program>, std::vector<std::uint32_t>> result) {
            if (result.first != program_) {
                return;
            }
            beginResetModel();
            rows_ = std::move(result.second);
            selected_.assign(rows_.size(), false);
            anchor_ = 0;
            endResetModel();
            Q_EMIT changed();
        });
}

int SymbolModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : count();
}

QHash<int, QByteArray> SymbolModel::roleNames() const {
    return {{NameRole, "name"},
            {KindRole, "kind"},
            {AddressRole, "address"},
            {SizeRole, "size"},
            {SelectedRole, "selected"}};
}

const Program::Symbol* SymbolModel::at(int row) const {
    return row >= 0 && row < count() ? &program_->symbols[rows_[static_cast<std::size_t>(row)]]
                                     : nullptr;
}

QVariant SymbolModel::data(const QModelIndex& index, int role) const {
    const Program::Symbol* const symbol = at(index.row());
    if (symbol == nullptr) {
        return {};
    }
    switch (role) {
    case NameRole:
        return text_of(program_->text(symbol->name));
    case KindRole: {
        static const std::array names{
            tr("Exported function"), tr("Imported function"), tr("Internal function"),
            tr("Exported data"),     tr("Imported data"),     tr("Internal data"),
            tr("Exported"),          tr("Imported"),          tr("Internal")};
        return names[(static_cast<std::size_t>(symbol->kind) * 3) +
                     static_cast<std::size_t>(symbol->scope)];
    }
    case AddressRole:
        return symbol->address == Program::none
                   ? QString()
                   : QStringLiteral("0x%1").arg(symbol->address, 0, 16);
    case SizeRole:
        return symbol->size == Program::none
                   ? QString()
                   : QLocale().toString(static_cast<qulonglong>(symbol->size));
    case SelectedRole:
        return selected_[static_cast<std::size_t>(index.row())] ? true : false;
    default:
        return {};
    }
}

void SymbolModel::setFilter(const QString& filter) {
    if (filter != filter_) {
        filter_ = filter;
        Q_EMIT filterChanged();
        update();
    }
}

void SymbolModel::setScope(int scope) {
    if (scope != scope_) {
        scope_ = scope;
        Q_EMIT filterChanged();
        update();
    }
}

void SymbolModel::sortBy(int column) {
    descending_ = column == sort_ && !descending_;
    sort_ = column;
    Q_EMIT changed();
    update();
}

void SymbolModel::select(int row, bool extend, bool add) {
    if (at(row) == nullptr) {
        return;
    }
    const auto place = static_cast<std::size_t>(row);
    if (add) {
        selected_[place] = !selected_[place];
        anchor_ = row;
    } else {
        std::ranges::fill(selected_, false);
        anchor_ = extend ? std::min(anchor_, count() - 1) : row;
        const auto [first, last] = std::minmax(anchor_, row);
        std::fill(selected_.begin() + first, selected_.begin() + last + 1, true);
    }
    Q_EMIT dataChanged(index(0), index(count() - 1), {SelectedRole});
}

void SymbolModel::selectAll() {
    if (count() > 0) {
        std::ranges::fill(selected_, true);
        Q_EMIT dataChanged(index(0), index(count() - 1), {SelectedRole});
    }
}

QString SymbolModel::selectedNames() const {
    std::string all;
    for (std::size_t row = 0; row < rows_.size(); ++row) {
        if (selected_[row]) {
            all += all.empty() ? "" : "\n";
            all += program_->text(program_->symbols[rows_[row]].name);
        }
    }
    return QString::fromStdString(all);
}

// ---------------------------------------------------------------- viewer

ProgramViewer::ProgramViewer(std::filesystem::path file, QObject* parent)
    : Viewer(parent), file_(std::move(file)) {
    open(0);
}

void ProgramViewer::open(std::size_t processor) {
    stamp_ = stamp_of(file_);
    background_.run(
        this,
        [file = file_, processor](const std::stop_token& stop) -> std::shared_ptr<const Program> {
            auto program = read_program(file, processor, stop);
            return program ? std::make_shared<const Program>(std::move(*program)) : nullptr;
        },
        [this](std::shared_ptr<const Program> program) {
            if (program == nullptr) {
                Q_EMIT failed({});
                return;
            }
            program_ = std::move(program);
            model_.setProgram(program_);
            Q_EMIT changed();
        });
}

void ProgramViewer::checkDisk() {
    const FileStamp now = stamp_of(file_);
    if (now != FileStamp{} && now != stamp_) {
        open(program_ != nullptr ? program_->chosen : 0);
    }
}

void ProgramViewer::setProcessor(int processor) {
    if (program_ != nullptr && processor != this->processor()) {
        open(static_cast<std::size_t>(std::max(processor, 0)));
    }
}

bool ProgramViewer::run(CommandId command) {
    switch (command) {
    case CommandId::Copy:
        if (const QString names = model_.selectedNames(); !names.isEmpty()) {
            QGuiApplication::clipboard()->setText(names);
        }
        return true;
    case CommandId::SelectAll:
        model_.selectAll();
        return true;
    case CommandId::Find:
        Q_EMIT filterWanted();
        return true;
    default:
        return Viewer::run(command);
    }
}

void ProgramViewer::showBytes(int row) {
    const Program::Symbol* const symbol = model_.at(row);
    if (symbol != nullptr && symbol->offset != Program::none) {
        Q_EMIT bytesWanted(symbol->offset, symbol->size != Program::none ? symbol->size : 1);
    }
}

QString ProgramViewer::type() const {
    if (program_ == nullptr) {
        return {};
    }
    const QString name = [this] {
        switch (program_->type) {
        case Program::Type::Program:
            return tr("Program");
        case Program::Type::Library:
            return tr("Library");
        case Program::Type::Object:
            return tr("Object file");
        case Program::Type::StaticLibrary:
            return tr("Static library");
        case Program::Type::Core:
            return tr("Memory of a stopped program");
        case Program::Type::Other:
            break;
        }
        return tr("Program");
    }();
    return name + u" · " + QString::fromStdString(program_->format);
}

QStringList ProgramViewer::processors() const {
    QStringList all;
    if (program_ != nullptr) {
        for (const std::string& each : program_->processors) {
            all += QString::fromStdString(each);
        }
        if (all.isEmpty() && !program_->processor.empty()) {
            all += QString::fromStdString(program_->processor);
        }
    }
    return all;
}

QStringList ProgramViewer::libraries() const {
    QStringList all;
    if (program_ != nullptr) {
        for (const std::string& each : program_->libraries) {
            all += QString::fromStdString(each);
        }
    }
    return all;
}

QString ProgramViewer::summary() const {
    const std::size_t count = program_ != nullptr ? program_->symbols.size() : 0;
    return count == 1 ? tr("1 symbol")
                      : tr("%1 symbols").arg(QLocale().toString(qulonglong{count}));
}

QString ProgramViewer::missing() const {
    return program_ == nullptr || program_->internal ? QString()
           : program_->format == "PE"
               ? tr("The internal symbols of a Windows program are in a separate .pdb file, which "
                    "Ord does not read.")
               : tr("This file has no internal symbols. Many programs come without them.");
}

QString ProgramViewer::notice() const {
    return program_ != nullptr && program_->more ? tr("This file has more symbols than Ord shows.")
                                                 : QString();
}

} // namespace ord
