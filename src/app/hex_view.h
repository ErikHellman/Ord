// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "hex_viewer.h"

#include <QColor>
#include <QFont>
#include <QPointer>
#include <QQuickItem>
#include <QTimer>
#include <QVariantAnimation>

namespace ord {

// Shows rows of bytes: their offset, their values in hex and as text. It reads only the rows on
// the screen.
class HexView : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(ord::HexViewer* file READ file WRITE setFile NOTIFY changed FINAL)
    Q_PROPERTY(QFont font READ font WRITE setFont NOTIFY changed FINAL)
    Q_PROPERTY(double topInset READ topInset WRITE setTopInset NOTIFY changed FINAL)
    Q_PROPERTY(double bottomInset MEMBER bottom_inset_ NOTIFY changed FINAL)
    Q_PROPERTY(QColor textColor MEMBER text_color_ NOTIFY changed FINAL)
    Q_PROPERTY(QColor caretColor MEMBER caret_color_ NOTIFY changed FINAL)
    Q_PROPERTY(QColor selectionColor MEMBER selection_color_ NOTIFY changed FINAL)
    Q_PROPERTY(QColor changedColor MEMBER changed_color_ NOTIFY changed FINAL)
    Q_PROPERTY(QColor gutterColor MEMBER gutter_color_ NOTIFY changed FINAL)
    Q_PROPERTY(double scrollPosition READ scrollPosition NOTIFY scrolled FINAL)
    Q_PROPERTY(double visiblePart READ visiblePart NOTIFY scrolled FINAL)

public:
    explicit HexView(QQuickItem* parent = nullptr);
    ~HexView() override;

    HexViewer* file() const { return file_; }
    void setFile(HexViewer* file);
    QFont font() const { return font_; }
    void setFont(const QFont& font);
    double topInset() const { return top_inset_; }
    void setTopInset(double inset);

    double scrollPosition() const;
    double visiblePart() const;
    Q_INVOKABLE void scrollToPart(double position);
    void scrollBy(double dy);

    // For tests
    int bytesInRow() const { return in_row_; }
    std::uint64_t topRow() const { return top_; }
    // The middle of a byte
    QPointF pointOf(std::uint64_t offset, HexViewer::Column column) const;

Q_SIGNALS:
    void changed();
    void scrolled();
    void scrolledByUser();
    void menuWanted(QPointF at);

protected:
    void componentComplete() override;
    void geometryChange(const QRectF& now, const QRectF& before) override;
    QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData* data) override;
    void keyPressEvent(QKeyEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseUngrabEvent() override;
    void wheelEvent(QWheelEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;

private:
    struct Place {
        std::uint64_t offset;
        HexViewer::Column column;
    };

    std::uint64_t size() const { return file_ != nullptr ? file_->bytes().size() : 0; }
    std::uint64_t rows() const;
    int screenRows() const;
    void layOut();
    void clampTop();
    void showCaret(bool middle);
    double hexX(int index) const; // the left edge of a byte in its row
    double textX(int index) const;
    // `column` keeps the drag in the column where it began.
    Place placeAt(QPointF point, std::optional<HexViewer::Column> column) const;
    void dragTo(QPointF point);

    QPointer<HexViewer> file_;
    QFont font_;
    double row_height_ = 1;
    double baseline_ = 0;
    double character_ = 1;
    int in_row_ = 16;
    int digits_ = 8;
    std::uint64_t top_ = 0; // the first row on the screen
    double hidden_ = 0;     // the part of it above the screen, or less than 0 below the inset
    double top_inset_ = 0;
    double bottom_inset_ = 0;
    QColor text_color_ = Qt::black;
    QColor caret_color_ = Qt::black;
    QColor selection_color_ = Qt::lightGray;
    QColor changed_color_ = Qt::yellow;
    QColor gutter_color_ = Qt::gray;

    QVariantAnimation wheel_glide_;
    double wheel_done_ = 0;
    double wheel_target_ = 0;
    std::optional<HexViewer::Column> drag_column_;
    QPointF drag_point_;
    QTimer drag_scroll_;
};

} // namespace ord
