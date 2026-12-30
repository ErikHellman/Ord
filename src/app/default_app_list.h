// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <QObject>
#include <QVariantList>
#include <QtQmlIntegration/qqmlintegration.h>

namespace ord {

// The types of files that Ord can open by default, for the settings. Nothing changes without a
// click of the user.
class DefaultAppList : public QObject {
    Q_OBJECT
    QML_ELEMENT
    // {title, types: [{title, app, isOrd, canUndo}], apps, isOrd, canUndo}
    Q_PROPERTY(QVariantList groups READ groups NOTIFY changed FINAL)
    // Without an entry in the menu of the desktop, no file can open in Ord.
    Q_PROPERTY(bool installed READ isInstalled NOTIFY changed FINAL)
    Q_PROPERTY(bool failed READ failed NOTIFY changed FINAL)

public:
    explicit DefaultAppList(QObject* parent = nullptr);

    QVariantList groups() const { return groups_; }
    bool isInstalled() const { return installed_; }
    bool failed() const { return failed_; }

    // A type of a group, or -1 for all
    Q_INVOKABLE void useOrd(int group, int type = -1);
    Q_INVOKABLE void undo(int group, int type = -1);
    Q_INVOKABLE void refresh();

Q_SIGNALS:
    void changed();

private:
    QVariantList groups_;
    bool installed_ = false;
    bool failed_ = false;
};

} // namespace ord
