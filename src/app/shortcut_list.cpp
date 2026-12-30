// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "shortcut_list.h"

#include "count_use.h"
#include "settings.h"

#include <QCoreApplication>

#include <algorithm>

namespace ord {

using namespace Qt::StringLiterals;

namespace {

QString translated(const char* text) {
    return QCoreApplication::translate("Command", text);
}

QString text_of(int key) {
    return key_caps(key).join(u'+');
}

int combined(int key, int modifiers) {
    const auto pressed =
        Qt::KeyboardModifiers::fromInt(static_cast<unsigned>(modifiers)) & ~Qt::KeypadModifier;
    return QKeyCombination(pressed, static_cast<Qt::Key>(key)).toCombined();
}

} // namespace

ShortcutList::ShortcutList(Settings& settings) : settings_(settings), rows_(found()) {
    connect(&settings, &Settings::changed, this, &ShortcutList::update);
}

std::vector<ShortcutList::Row> ShortcutList::found() const {
    std::vector<Row> all;
    for (const Command& command : commands()) {
        Row row{.command = &command,
                .title = translated(command.title),
                .section = translated(command.group),
                .keys = {},
                .more = {}};
        const QList<int> keys = settings_.keymap().keys(command);
        if (!keys.empty()) {
            row.keys = key_caps(keys.front());
        }
        QStringList more;
        for (const int key : keys.mid(1)) {
            if (const QString text = text_of(key); text != row.keys.join(u'+')) {
                more.append(text);
            }
        }
        row.more = more.join(u", "_s);
        all.push_back(std::move(row));
    }
    // Each group once, in the order of the commands
    QStringList sections;
    for (const Row& row : all) {
        if (!sections.contains(row.section)) {
            sections.append(row.section);
        }
    }
    std::ranges::stable_sort(all, {},
                             [&](const Row& row) { return sections.indexOf(row.section); });
    for (const FixedKey& key : fixed_keys()) {
        all.push_back({.title = translated(key.title),
                       .section = tr("Fixed"),
                       .keys = translated(key.keys).split(u' '),
                       .more = {}});
    }
    const QStringList words = filter_.split(u' ', Qt::SkipEmptyParts);
    std::erase_if(all, [&words](const Row& row) {
        const QString text =
            row.title + u' ' + row.section + u' ' + row.keys.join(u'+') + u' ' + row.more;
        return !std::ranges::all_of(words, [&text](const QString& word) {
            return text.contains(word, Qt::CaseInsensitive);
        });
    });
    return all;
}

void ShortcutList::update() {
    std::vector<Row> now = found();
    if (now == rows_) {
        return;
    }
    // The rows stay the same if only keys change, so that the list does not jump.
    const bool same = std::ranges::equal(now, rows_, {}, &Row::title, &Row::title);
    if (!same) {
        beginResetModel();
    }
    rows_ = std::move(now);
    if (!same) {
        endResetModel();
    } else if (!rows_.empty()) {
        Q_EMIT dataChanged(index(0), index(count() - 1));
    }
    Q_EMIT filterChanged();
    Q_EMIT changed();
}

void ShortcutList::setFilter(const QString& filter) {
    if (filter != filter_) {
        filter_ = filter;
        update();
        Q_EMIT filterChanged();
    }
}

int ShortcutList::changes() const {
    return static_cast<int>(settings_.keymap().changes());
}

int ShortcutList::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : count();
}

QVariant ShortcutList::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= count()) {
        return {};
    }
    const Row& row = rows_[static_cast<std::size_t>(index.row())];
    switch (role) {
    case TitleRole:
        return row.title;
    case SectionRole:
        return row.section;
    case KeysRole:
        return row.keys;
    case MoreRole:
        return row.more;
    case ChangedRole:
        return row.command != nullptr && settings_.keymap().isChanged(*row.command);
    case FixedRole:
        return row.command == nullptr;
    default:
        return {};
    }
}

QHash<int, QByteArray> ShortcutList::roleNames() const {
    return {{TitleRole, "title"_ba}, {SectionRole, "section"_ba}, {KeysRole, "keys"_ba},
            {MoreRole, "more"_ba},   {ChangedRole, "changed"_ba}, {FixedRole, "fixed"_ba}};
}

const Command* ShortcutList::commandAt(int row) const {
    return row >= 0 && row < count() ? rows_[static_cast<std::size_t>(row)].command : nullptr;
}

QStringList ShortcutList::caps(int modifiers) {
    QStringList caps = key_caps(combined(Qt::Key_A, modifiers));
    caps.removeLast();
    return caps;
}

QVariantMap ShortcutList::check(int row, int key, int modifiers) const {
    const int wanted = combined(key, modifiers);
    const Command* const command = commandAt(row);
    const Command* const other = settings_.keymap().command(QKeyCombination::fromCombined(wanted));
    QString problem;
    QString question;
    switch (problem_of(wanted)) {
    case KeyProblem::TypesText:
        problem = tr("This key types text. Add Ctrl or Alt.");
        break;
    case KeyProblem::OfTheDesktop:
        problem = tr("Your desktop uses this key.");
        break;
    case KeyProblem::Fixed:
        problem = tr("This key always does the same in Ord.");
        break;
    case KeyProblem::None:
        if (other != nullptr && other != command) {
            question = tr("“%1” has this key now.").arg(translated(other->title));
        } else if (other == nullptr && moves_in_text(wanted)) {
            question = tr("This key moves the caret or deletes text now.");
        }
        break;
    }
    return {{u"keys"_s, key_caps(wanted)}, {u"problem"_s, problem}, {u"question"_s, question}};
}

void ShortcutList::count(const char* change, const Command& command) {
    count_use("shortcut_change", {{"kind", change}, {"command", command.name}});
}

void ShortcutList::recording(int row) const {
    if (const Command* command = commandAt(row)) {
        count_use("shortcut_record", {{"command", command->name}});
    }
}

void ShortcutList::set(int row, int key, int modifiers) {
    if (const Command* command = commandAt(row)) {
        count("set", *command);
        settings_.setKeys(*command, QList<int>{combined(key, modifiers)});
    }
}

void ShortcutList::clear(int row) {
    if (const Command* command = commandAt(row)) {
        count("removed", *command);
        settings_.setKeys(*command, QList<int>{});
    }
}

void ShortcutList::restore(int row) {
    if (const Command* command = commandAt(row)) {
        count("reset", *command);
        settings_.setKeys(*command, std::nullopt);
    }
}

void ShortcutList::restoreAll() {
    count_use("shortcut_change", {{"kind", "reset_all"}});
    settings_.restoreAllKeys();
}

} // namespace ord
