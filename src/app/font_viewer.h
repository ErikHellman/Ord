// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "background.h"
#include "viewer.h"

#include "core/font.h"

#include <QColor>
#include <QQuickItem>
#include <QVariant>

#include <memory>
#include <optional>

namespace ord {

// A font in a file: a sample, what it says about itself, and its characters. It is not installed.
class FontViewer : public Viewer {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the document")
    Q_PROPERTY(bool ready READ isReady NOTIFY changed FINAL)
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL)
    Q_PROPERTY(QString subtitle READ subtitle NOTIFY changed FINAL)
    Q_PROPERTY(QVariantList facts READ facts NOTIFY changed FINAL)
    Q_PROPERTY(QStringList fonts READ fonts NOTIFY changed FINAL) // those in the file
    Q_PROPERTY(int font READ font WRITE setFont NOTIFY changed FINAL)
    Q_PROPERTY(int characters READ characters NOTIFY changed FINAL) // how many
    Q_PROPERTY(QString sample READ sample NOTIFY changed FINAL)
    // The selected character, or -1
    Q_PROPERTY(int selected READ selected WRITE setSelected NOTIFY selectedChanged FINAL)
    Q_PROPERTY(QString selectedCode READ selectedCode NOTIFY selectedChanged FINAL)
    Q_PROPERTY(QString selectedName READ selectedName NOTIFY selectedChanged FINAL)

public:
    explicit FontViewer(std::filesystem::path file, QObject* parent = nullptr);

    QString page() const override { return QStringLiteral("FontPage.qml"); }
    bool run(CommandId command) override;
    void checkDisk() override;

    bool isReady() const { return shown_ != nullptr; }
    const Font* shown() const { return shown_.get(); }
    QString title() const;
    QString subtitle() const;
    QVariantList facts() const { return facts_; }
    QStringList fonts() const { return names_; }
    int font() const { return number_; }
    void setFont(int number);
    int characters() const;
    QString sample() const;
    QString characterAt(int place) const;
    int selected() const { return selected_; }
    void setSelected(int place);
    QString selectedCode() const;
    QString selectedName() const;

Q_SIGNALS:
    void changed();
    void selectedChanged();

private:
    // Without a number the one for usual text
    void open(std::optional<int> number);

    std::filesystem::path file_;
    FileStamp stamp_;
    std::shared_ptr<const Font> shown_;
    QStringList names_;
    int number_ = 0;
    QVariantList facts_;
    int selected_ = -1;
    Background background_;
};

// Text in the font of a viewer: a line, or a row of its characters in cells
class FontText : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(ord::FontViewer* viewer READ viewer WRITE setViewer NOTIFY changed FINAL)
    Q_PROPERTY(QString text MEMBER text_ NOTIFY changed FINAL)
    // The first character of the row, and how many it has. Without cells it shows the text.
    Q_PROPERTY(int first MEMBER first_ NOTIFY changed FINAL)
    Q_PROPERTY(int cells MEMBER cells_ NOTIFY changed FINAL)
    Q_PROPERTY(double size MEMBER size_ NOTIFY changed FINAL)
    Q_PROPERTY(QColor color MEMBER color_ NOTIFY changed FINAL)

public:
    explicit FontText(QQuickItem* parent = nullptr);

    FontViewer* viewer() const { return viewer_; }
    void setViewer(FontViewer* viewer);

Q_SIGNALS:
    void changed();

protected:
    void geometryChange(const QRectF& now, const QRectF& before) override;
    void itemChange(ItemChange change, const ItemChangeData& data) override;
    QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData* data) override;

private:
    void redraw();

    QPointer<FontViewer> viewer_;
    QString text_;
    int first_ = 0;
    int cells_ = 0;
    double size_ = 24;
    QColor color_ = Qt::black;
    bool stale_ = true;
};

} // namespace ord
