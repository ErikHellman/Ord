// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "background.h"
#include "pdf_viewer.h"
#include "spoken.h"

#include <QColor>
#include <QImage>
#include <QPointer>
#include <QQuickItem>
#include <QTimer>
#include <QVariantAnimation>

#include <compare>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace ord {

// Draws the pages that are on the screen, in tiles. A tile shows as it was, in another size, until
// the sharp one is there.
class PdfView : public QQuickItem, public Spoken {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(ord::PdfViewer* viewer READ viewer WRITE setViewer NOTIFY viewerChanged FINAL)
    Q_PROPERTY(double bottomInset MEMBER bottom_inset_ NOTIFY lookChanged FINAL)
    Q_PROPERTY(QColor lineColor MEMBER line_color_ NOTIFY lookChanged FINAL)
    // These are seen through, because the pages are always white.
    Q_PROPERTY(QColor selectionColor MEMBER selection_color_ NOTIFY lookChanged FINAL)
    Q_PROPERTY(QColor matchColor MEMBER match_color_ NOTIFY lookChanged FINAL)
    Q_PROPERTY(QColor currentMatchColor MEMBER current_match_color_ NOTIFY lookChanged FINAL)
    // Of what is selected
    Q_PROPERTY(QColor focusColor MEMBER focus_color_ NOTIFY lookChanged FINAL)
    // Where the annotation is that the user writes in, and the pixels of a point
    Q_PROPERTY(QRectF writingArea READ writingArea NOTIFY writingMoved FINAL)
    Q_PROPERTY(double pointScale READ perPoint NOTIFY scrolled FINAL)
    // The text that the user typed last has to stay until the page shows it.
    Q_PROPERTY(bool typedShows READ typedShows NOTIFY writingMoved FINAL)
    Q_PROPERTY(double scrollPosition READ scrollPosition NOTIFY scrolled FINAL)
    Q_PROPERTY(double visiblePart READ visiblePart NOTIFY scrolled FINAL)
    Q_PROPERTY(QString zoomText READ zoomText NOTIFY scrolled FINAL)
    // The link below the pointer
    Q_PROPERTY(QString link READ link NOTIFY hoverChanged FINAL)
    Q_PROPERTY(QRectF linkArea READ linkArea NOTIFY hoverChanged FINAL)

public:
    explicit PdfView(QQuickItem* parent = nullptr);
    ~PdfView() override;

    PdfViewer* viewer() const { return viewer_; }
    void setViewer(PdfViewer* viewer);
    double scrollPosition() const;
    double visiblePart() const;
    QString zoomText() const;
    QString link() const { return link_; }
    QRectF linkArea() const { return link_area_; }

    QRectF writingArea() const;
    bool typedShows() const { return typed_page_ >= 0; }
    double perPoint() const;

    Q_INVOKABLE void scrollToPart(double position);
    Q_INVOKABLE void zoomAt(QPointF point, double factor);
    Q_INVOKABLE void fit();
    void scrollBy(double dx, double dy);

    // The page that shows
    QString spokenText() const override;
    qsizetype spokenPlace() const override { return 0; }

    // For tests
    QRectF areaOf(const PdfAnnotation& annotation) const;
    QRectF areaOf(int page) const;
    bool isSharp() const; // all that shows is rendered
    bool hasSelection() const { return anchor_ != caret_; }
    std::shared_ptr<const Pdf::Text> textOf(int page) const;

Q_SIGNALS:
    void viewerChanged();
    void lookChanged();
    void scrolled();
    void scrolledByUser();
    void hoverChanged();
    void linkOpened(const QString& target);
    void copyRefused();
    void writingMoved();
    void menuWanted(QPointF at);

protected:
    bool event(QEvent* event) override;
    void componentComplete() override;
    void geometryChange(const QRectF& now, const QRectF& before) override;
    void itemChange(ItemChange change, const ItemChangeData& data) override;
    QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData* data) override;
    void keyPressEvent(QKeyEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void mouseUngrabEvent() override;
    void hoverMoveEvent(QHoverEvent* event) override;
    void hoverLeaveEvent(QHoverEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    struct Place { // before a character
        int page = 0;
        int character = 0;
        auto operator<=>(const Place&) const = default;
    };
    struct Key {
        int page = 0;
        int scale = 0; // pixels of the device for 1000 points
        int column = 0;
        int row = 0;
        auto operator<=>(const Key&) const = default;
    };
    struct Tile {
        Key key;
        std::uint64_t file = 0;
        std::uint64_t edit = 0;  // of the annotations of the page
        QImage image;            // until the texture is there
        QSGNode* node = nullptr; // belongs to the scene
        std::size_t bytes = 0;
    };

    // A line of the pen that the page does not show yet
    struct Ink {
        int page = 0;
        std::vector<PdfPoint> points;
        float width = 0;
        QColor color;
        std::uint64_t edit = 0;
    };
    enum class Drag : std::uint8_t { None, Text, Mark, LeftHandle, RightHandle, Pen, NewBox };
    struct Hit {
        std::uint32_t id = 0;
        bool sign = false; // the small sheet of a mark with a note
    };

    double fitting() const;       // the size of a point at zoom 1
    double topOf(int page) const; // in pixels, from the top of all
    double heightOfAll() const;
    double top() const; // what is above the view
    int pageAt(double y) const;
    void setTop(double y);
    void hasMoved();
    void measure();
    int deviceScale() const;
    std::vector<Key> wanted() const;
    bool isRight(const Tile& tile) const; // shows the page as it is now
    void pump();                          // renders the next tile, or reads the next text
    std::optional<Place> placeAt(QPointF point) const;
    const Pdf::Link* linkAt(QPointF point, int* page) const;
    void hover(std::optional<QPointF> point);
    void select(Place anchor, Place caret);
    void dragTo(QPointF point);
    void copy();
    void showMatch();
    void showArea(const QRectF& area); // scrolls as little as possible

    PdfMarks* marks() const { return viewer_ != nullptr ? viewer_->marks() : nullptr; }
    void takeEdits();
    void dropShown(); // the lines that the pages show now
    PdfPoint inPage(int page, QPointF point) const;
    QRectF signOf(const PdfAnnotation& mark) const;
    Hit annotationAt(QPointF point) const;
    int handleAt(QPointF point) const; // -1 for the left one, 1 for the right one, or 0
    std::optional<Qt::CursorShape> cursorAt(QPointF point) const;
    bool pressMark(QPointF point);
    bool moveMark(QPointF point);
    bool releaseMark(QPointF point);
    bool keyForMark(QKeyEvent* event);
    void markText(PdfAnnotation::Kind kind);
    void paintMarks(QSGNode* parent, int first, int last);
    void glideBy(double dy);

    QPointer<PdfViewer> viewer_;
    std::shared_ptr<Pdf> pdf_; // the one that is measured
    std::uint64_t file_ = 0;   // counts them
    std::vector<double> tops_; // of each page, in points. The end is last.
    double widest_ = 1;
    PdfViewer::Position at_;
    double bottom_inset_ = 0;
    QColor line_color_ = Qt::gray;
    QColor selection_color_ = QColor(80, 140, 255, 90);
    QColor match_color_ = QColor(255, 220, 0, 90);
    QColor current_match_color_ = QColor(255, 150, 0, 130);

    std::list<Tile> tiles_; // the last used one is at the end
    std::optional<Key> rendering_;
    bool reading_ = false;
    std::map<int, std::shared_ptr<const Pdf::Text>> texts_;
    std::vector<QSGNode*> dropped_;
    QTimer settle_; // a zoom has to stay for a moment before it renders
    Background background_;
    Background copying_;

    Place anchor_;
    Place caret_;
    QString link_;
    QRectF link_area_;
    std::optional<Pdf::Link> pressed_link_;
    QColor focus_color_ = Qt::blue;
    Drag drag_ = Drag::None;
    bool swallow_ = false;      // this click only closed something
    std::uint32_t pressed_ = 0; // an annotation, with a click on it so far
    bool pressed_sign_ = false;
    bool was_selected_ = false;
    int drag_page_ = 0;
    PdfPoint drag_from_;   // in the page
    PdfPoint drag_corner_; // of the annotation then
    float drag_right_ = 0;
    PdfPen pen_;
    std::vector<Ink> inks_;
    int typed_page_ = -1;
    std::uint64_t typed_edit_ = 0;
    QRectF typed_area_; // in the page
    Background marking_;
    bool dragging_ = false;
    bool moved_ = false;
    QPointF press_point_;
    QPointF drag_point_;
    QTimer drag_scroll_;
    QTimer triple_;
    QVariantAnimation glide_;
    double glide_done_ = 0;
    double glide_target_ = 0;
};

} // namespace ord
