// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <QQuickPaintedItem>

namespace ord {

// A small picture of a theme: light above the diagonal, dark below it.
class ThemeSwatch : public QQuickPaintedItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString theme MEMBER theme_ NOTIFY changed FINAL)

public:
    explicit ThemeSwatch(QQuickItem* parent = nullptr);
    void paint(QPainter* painter) override;

    // The names of all themes
    Q_INVOKABLE static QStringList themes();
    Q_INVOKABLE static QString titleOf(const QString& theme);

Q_SIGNALS:
    void changed();

private:
    QString theme_;
};

} // namespace ord
