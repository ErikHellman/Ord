// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "commands.h"

#include <QAbstractListModel>
#include <QVariantMap>
#include <QtQmlIntegration/qqmlintegration.h>

#include <vector>

namespace ord {

class Settings;

// All commands with their keys, for the settings. Changes the keys.
class ShortcutList : public QAbstractListModel {
    Q_OBJECT
    QML_ANONYMOUS
    // Each word can match the name, the group or a key, such as "ctrl+k".
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY filterChanged FINAL)
    Q_PROPERTY(int changes READ changes NOTIFY changed FINAL)
    Q_PROPERTY(int count READ count NOTIFY filterChanged FINAL)

public:
    enum Role : std::uint16_t {
        TitleRole = Qt::UserRole,
        SectionRole,
        KeysRole,    // the parts of the first key
        MoreRole,    // the other keys, as text
        ChangedRole, // the user has set it
        FixedRole    // nobody can set it
    };

    explicit ShortcutList(Settings& settings);

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString filter() const { return filter_; }
    void setFilter(const QString& filter);
    int changes() const;
    int count() const { return static_cast<int>(rows_.size()); }

    // The modifiers that are down, while the user has not pressed the key yet
    Q_INVOKABLE static QStringList caps(int modifiers);
    // What happens with this key: "problem" is why it is not possible, and "question" is what the
    // user must agree to. Both are empty if nothing is in the way.
    Q_INVOKABLE QVariantMap check(int row, int key, int modifiers) const;
    // The user can press the new key of this row now.
    Q_INVOKABLE void recording(int row) const;
    Q_INVOKABLE void set(int row, int key, int modifiers);
    Q_INVOKABLE void clear(int row);
    Q_INVOKABLE void restore(int row);
    Q_INVOKABLE void restoreAll();

Q_SIGNALS:
    void filterChanged();
    void changed();

private:
    struct Row {
        const Command* command = nullptr; // null for a fixed key
        QString title;
        QString section;
        QStringList keys;
        QString more;
        bool operator==(const Row&) const = default;
    };
    std::vector<Row> found() const;
    void update();
    static void count(const char* change, const Command& command);
    const Command* commandAt(int row) const;

    Settings& settings_;
    QString filter_;
    std::vector<Row> rows_;
};

} // namespace ord
