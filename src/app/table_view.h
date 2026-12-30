// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "table_preview.h"

#include <QColor>
#include <QFont>
#include <QFontMetricsF>
#include <QPointer>
#include <QQuickItem>
#include <QTimer>
#include <QVariantAnimation>

namespace ord {

// Draws the cells of a table that are on the screen, and the numbers of their lines. The header is
// a row of items above it, which asks here for its places.
class TableView : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(ord::TablePreview* table READ table WRITE setTable NOTIFY lookChanged FINAL)
    Q_PROPERTY(QFont font READ font WRITE setFont NOTIFY lookChanged FINAL)
    Q_PROPERTY(QFont headerFont MEMBER header_font_ NOTIFY lookChanged FINAL)
    Q_PROPERTY(double zoom READ zoom WRITE setZoom NOTIFY lookChanged FINAL)
    Q_PROPERTY(double headerHeight READ headerHeight NOTIFY moved FINAL)
    Q_PROPERTY(double bottomInset MEMBER bottom_inset_ NOTIFY lookChanged FINAL)
    Q_PROPERTY(QColor textColor MEMBER text_color_ NOTIFY lookChanged FINAL)
    Q_PROPERTY(QColor gutterColor MEMBER gutter_color_ NOTIFY lookChanged FINAL)
    Q_PROPERTY(QColor lineColor MEMBER line_color_ NOTIFY lookChanged FINAL)
    Q_PROPERTY(QColor selectionColor MEMBER selection_color_ NOTIFY lookChanged FINAL)
    Q_PROPERTY(QColor weakSelectionColor MEMBER weak_selection_color_ NOTIFY lookChanged FINAL)
    // The columns on the screen. Bindings to leftOf() and widthOf() use the counter.
    Q_PROPERTY(int firstColumn READ firstColumn NOTIFY moved FINAL)
    Q_PROPERTY(int shownColumns READ shownColumns NOTIFY moved FINAL)
    Q_PROPERTY(int places READ places NOTIFY moved FINAL)
    Q_PROPERTY(double gutterWidth READ gutterWidth NOTIFY moved FINAL)
    Q_PROPERTY(double scrollPosition READ scrollPosition NOTIFY scrolled FINAL)
    Q_PROPERTY(double visiblePart READ visiblePart NOTIFY scrolled FINAL)
    // The whole text of the cell below the pointer, if a part of it does not show
    Q_PROPERTY(QString hiddenText READ hiddenText NOTIFY hoverChanged FINAL)
    // For screen readers: "City: Oslo, People: 700,000" of the row that the keyboard chose
    Q_PROPERTY(QString spokenRow MEMBER spoken_row_ NOTIFY rowSpoken FINAL)
    Q_PROPERTY(QRectF hiddenTextArea READ hiddenTextArea NOTIFY hoverChanged FINAL)

public:
    explicit TableView(QQuickItem* parent = nullptr);
    ~TableView() override;

    TablePreview* table() const { return table_; }
    void setTable(TablePreview* table);
    QFont font() const { return font_; }
    void setFont(const QFont& font);
    double zoom() const { return zoom_; }
    void setZoom(double zoom);
    double headerHeight() const;
    double gutterWidth() const { return gutter_width_; }
    int firstColumn() const { return first_column_; }
    int shownColumns() const { return shown_columns_; }
    int places() const { return places_; }
    QString hiddenText() const { return hidden_text_; }
    QRectF hiddenTextArea() const { return hidden_area_; }

    Q_INVOKABLE double leftOf(int column) const; // in this item
    Q_INVOKABLE double widthOf(int column) const;
    Q_INVOKABLE void setWidthOf(int column, double width);
    Q_INVOKABLE void fitColumn(int column);
    Q_INVOKABLE void showColumn(int column);

    double scrollPosition() const;
    double visiblePart() const;
    Q_INVOKABLE void scrollToPart(double position);
    void scrollBy(double dx, double dy);
    double rowHeight() const { return row_height_; }
    // The place of a row in the order that shows, for tests
    std::optional<std::size_t> placeAt(QPointF point) const;

Q_SIGNALS:
    void lookChanged();
    void moved();
    void scrolled();
    void scrolledByUser();
    void hoverChanged();
    void menuWanted(QPointF at);
    void rowSpoken();
    void headerWanted(); // the keyboard goes to the header

protected:
    void componentComplete() override;
    void geometryChange(const QRectF& now, const QRectF& before) override;
    QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData* data) override;
    void keyPressEvent(QKeyEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseUngrabEvent() override;
    void hoverMoveEvent(QHoverEvent* event) override;
    void hoverLeaveEvent(QHoverEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;

private:
    QString spoken_row_;
    double contentHeight() const { return height() - headerHeight() - bottom_inset_; }
    std::size_t count() const { return table_ != nullptr ? table_->rows().size() : 0; }
    std::optional<int> columnAt(double x) const;
    double naturalWidth(int column, bool all) const;
    void measure();
    void measureColumns();
    void clamp();
    void hasMoved();
    void showLine(double line);
    void showPlace(std::size_t place);
    void hover(std::optional<QPointF> point);
    // Selects the rows from the anchor to this place.
    void selectTo(std::size_t place, bool keep);
    void dragTo(QPointF point);

    QPointer<TablePreview> table_;
    QFont font_;
    QFont header_font_;
    QFontMetricsF metrics_;
    double zoom_ = 1;
    double row_height_ = 28;
    double baseline_ = 0;
    double gutter_width_ = 40;
    std::vector<double> widths_;
    std::vector<double> lefts_; // and the end
    int first_column_ = 0;
    int shown_columns_ = 0;
    int places_ = 0;
    double bottom_inset_ = 0;
    QColor text_color_ = Qt::black;
    QColor gutter_color_ = Qt::gray;
    QColor line_color_ = Qt::lightGray;
    QColor selection_color_ = Qt::yellow;
    QColor weak_selection_color_ = Qt::lightGray;

    std::size_t anchor_ = 0; // places
    std::size_t caret_ = 0;
    QString hidden_text_;
    QRectF hidden_area_;
    bool dragging_ = false;
    bool drag_keeps_ = false;
    QPointF drag_point_;
    QTimer drag_scroll_;
    QVariantAnimation wheel_glide_;
    double wheel_done_ = 0;
    double wheel_target_ = 0;
};

} // namespace ord
