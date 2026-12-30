// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "page_layout.h"
#include "page_preview.h"
#include "spoken.h"

#include <QPointer>
#include <QQuickItem>
#include <QTimer>
#include <QVariantAnimation>

#include <compare>
#include <map>
#include <memory>
#include <optional>
#include <set>

namespace ord {

// Draws a page: the blocks that are on the screen, each with its text, shapes and pictures.
class PageView : public QQuickItem, public Spoken {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(ord::PagePreview* page READ page WRITE setPage NOTIFY lookChanged FINAL)
    Q_PROPERTY(double textSize READ textSize WRITE setTextSize NOTIFY lookChanged FINAL)
    Q_PROPERTY(QString codeFont READ codeFont WRITE setCodeFont NOTIFY lookChanged FINAL)
    Q_PROPERTY(double codeSize READ codeSize WRITE setCodeSize NOTIFY lookChanged FINAL)
    // 0 standard, 1 wide, 2 full
    Q_PROPERTY(int columnWidth READ columnWidth WRITE setColumnWidth NOTIFY lookChanged FINAL)
    Q_PROPERTY(double scrollPosition READ scrollPosition NOTIFY scrolled FINAL)
    Q_PROPERTY(double visiblePart READ visiblePart NOTIFY scrolled FINAL)
    // The link below the pointer
    Q_PROPERTY(QString link READ link NOTIFY hoverChanged FINAL)
    Q_PROPERTY(QRectF linkArea READ linkArea NOTIFY hoverChanged FINAL)
    // The code below the pointer, for its button. Empty if there is none.
    Q_PROPERTY(QRectF codeArea READ codeArea NOTIFY hoverChanged FINAL)
    // The diagram there, which has a zoom of its own. 0 if it is code.
    Q_PROPERTY(int diagramZoom READ diagramZoom NOTIFY hoverChanged FINAL)
    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY selectionChanged FINAL)

public:
    explicit PageView(QQuickItem* parent = nullptr);
    ~PageView() override;

    PagePreview* page() const { return page_; }
    void setPage(PagePreview* page);
    double textSize() const { return look_.size; }
    void setTextSize(double size);
    QString codeFont() const { return look_.code_font; }
    void setCodeFont(const QString& font);
    double codeSize() const { return look_.code_size; }
    void setCodeSize(double size);
    int columnWidth() const { return column_width_; }
    void setColumnWidth(int width);

    double scrollPosition() const;
    double visiblePart() const;
    Q_INVOKABLE void scrollToPart(double position);
    void scrollBy(double dy);
    QString link() const { return link_; }
    QRectF linkArea() const { return link_area_; }
    QRectF codeArea() const { return code_area_; }
    bool hasSelection() const { return anchor_ != caret_; }

    Q_INVOKABLE void copy() const;
    Q_INVOKABLE void copyCode() const; // at codeArea
    int diagramZoom() const;
    // Nearer (1), farther (-1), or all of it (0)
    Q_INVOKABLE void zoomDiagram(int step);
    Q_INVOKABLE void selectAll();
    QString selectedText() const;
    // Goes to the heading of a link such as #name. False if there is none.
    Q_INVOKABLE bool showAnchor(const QString& name);
    void showLine(double line);

    QString spokenText() const override;
    qsizetype spokenPlace() const override;

    // For tests
    PageLayout* layout() const { return layout_.get(); }
    double topOf(std::size_t block) const;
    double columnLeft() const;

Q_SIGNALS:
    void lookChanged();
    void scrolled();
    void scrolledByUser();
    void hoverChanged();
    void selectionChanged();
    void linkOpened(const QString& target);
    void menuWanted(QPointF at);

protected:
    bool event(QEvent* event) override;
    void componentComplete() override;
    void geometryChange(const QRectF& now, const QRectF& before) override;
    QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData* data) override;
    void keyPressEvent(QKeyEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseUngrabEvent() override;
    void hoverMoveEvent(QHoverEvent* event) override;
    void hoverLeaveEvent(QHoverEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    struct Place {
        std::size_t block = 0;
        std::size_t piece = 0;
        qsizetype offset = 0;
        auto operator<=>(const Place&) const = default;
    };
    struct Zoom {
        double scale = 1; // more than what fits
        QPointF from;     // in the diagram
        std::uint64_t id = 0;
    };
    // The nearest place that shows no more empty space than needed
    static QPointF placeOf(const PageLayout::Block& block, const Zoom& zoom);
    std::optional<std::size_t> diagramAt(QPointF point) const;
    void zoomDiagram(std::size_t block, double factor, std::optional<QPointF> at);
    // False if there is no more of it on that side
    bool moveDiagram(std::size_t block, QPointF by);
    bool diagramKey(int key);
    bool nextDiagram(int step);
    void readTheme();
    void rebuild(); // after the content or the width has changed
    void clamp();
    void hasMoved();
    std::optional<std::size_t> blockAt(double y, double* top) const;
    std::optional<Place> placeAt(QPointF point, bool near) const;
    const PageStyle* styleAt(QPointF point) const;
    void hover(std::optional<QPointF> point);
    void select(Place anchor, Place caret);
    // The selected part of a piece
    std::pair<qsizetype, qsizetype> selectedIn(std::size_t block, std::size_t piece) const;
    void glideBy(double dy);
    void dragTo(QPointF point);
    double shiftOf(std::size_t block) const;

    QPointer<PagePreview> page_;
    PageLook look_;
    int column_width_ = 0;
    std::unique_ptr<PageLayout> layout_;
    // The first block on the screen, and how much of it is above
    std::size_t first_ = 0;
    double hidden_ = 0;
    bool lined_up_ = false;             // the place comes from the line of the text
    std::map<std::size_t, Zoom> zooms_; // of diagrams
    std::uint64_t newest_zoom_ = 0;
    std::optional<std::size_t> active_;    // the diagram with the keyboard
    std::optional<std::size_t> dragged_;   // the diagram that the pointer moves
    std::map<std::size_t, double> shifts_; // of wide code and tables
    QString link_;
    QRectF link_area_;
    QRectF code_area_;
    std::size_t code_block_ = 0;
    Place anchor_;
    Place caret_;
    std::uint64_t selection_id_ = 0;
    std::optional<std::int32_t> pressed_link_;
    std::optional<std::size_t> pressed_task_;
    QPointF press_point_;
    bool dragging_ = false;
    bool moved_ = false;
    QPointF drag_point_;
    QTimer drag_scroll_;
    QTimer triple_;
    QVariantAnimation glide_;
    double glide_done_ = 0;
    double glide_target_ = 0;
};

} // namespace ord
