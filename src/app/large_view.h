// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "large_file.h"
#include "spoken.h"
#include "text_layouts.h"

#include <QPointer>
#include <QQuickItem>
#include <QTimer>
#include <QVariantAnimation>

namespace ord {

// Shows the lines of a LargeFile. It holds only some screens of them as a text, which it lays out
// as the editor does. The scroll position is the first line and the hidden part of its height.
class LargeView : public QQuickItem, public Spoken {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(ord::LargeFile* file READ file WRITE setFile NOTIFY fileChanged FINAL)
    Q_PROPERTY(QFont font READ font WRITE setFont NOTIFY changed FINAL)
    Q_PROPERTY(bool wrap READ wrap WRITE setWrap NOTIFY changed FINAL)
    Q_PROPERTY(bool lineNumbers READ lineNumbers WRITE setLineNumbers NOTIFY changed FINAL)
    Q_PROPERTY(double topInset READ topInset WRITE setTopInset NOTIFY changed FINAL)
    Q_PROPERTY(double bottomInset MEMBER bottom_inset_ NOTIFY changed FINAL)
    Q_PROPERTY(QColor textColor MEMBER text_color_ NOTIFY changed FINAL)
    Q_PROPERTY(QColor caretColor MEMBER caret_color_ NOTIFY changed FINAL)
    Q_PROPERTY(QColor selectionColor MEMBER selection_color_ NOTIFY changed FINAL)
    Q_PROPERTY(QColor currentLineColor MEMBER current_line_color_ NOTIFY changed FINAL)
    Q_PROPERTY(QColor matchColor MEMBER match_color_ NOTIFY changed FINAL)
    Q_PROPERTY(QColor matchBorderColor MEMBER match_border_color_ NOTIFY changed FINAL)
    Q_PROPERTY(QColor gutterColor MEMBER gutter_color_ NOTIFY changed FINAL)
    Q_PROPERTY(double scrollPosition READ scrollPosition NOTIFY scrolled FINAL)
    Q_PROPERTY(double visiblePart READ visiblePart NOTIFY scrolled FINAL)
    // "Ln 1,234, Col 5"
    Q_PROPERTY(QString place READ place NOTIFY placeChanged FINAL)
    Q_PROPERTY(QString caretLine READ caretLine NOTIFY placeChanged FINAL) // its text

public:
    explicit LargeView(QQuickItem* parent = nullptr);
    ~LargeView() override;

    LargeFile* file() const { return file_; }
    void setFile(LargeFile* file);
    QFont font() const { return font_; }
    void setFont(const QFont& font);
    bool wrap() const { return wrap_; }
    void setWrap(bool wrap);
    bool lineNumbers() const { return line_numbers_; }
    void setLineNumbers(bool shown);
    double topInset() const { return top_inset_; }
    void setTopInset(double inset);

    double scrollPosition() const;
    double visiblePart() const;
    Q_INVOKABLE void scrollToPart(double position);
    void scrollBy(double dx, double dy);
    // The last line shows, so the view stays at the end when the file grows.
    bool atEnd() const;
    QString place() const;

    std::uint64_t anchor() const { return anchor_; }
    std::uint64_t caret() const { return caret_; }
    void setCaret(std::uint64_t offset, bool select = false);
    // The lines on the screen
    QString spokenText() const override { return shownLines().join(u'\n'); }
    qsizetype spokenPlace() const override;
    QString caretLine() const;
    QStringList shownLines() const;
    std::uint64_t topLine() const;

Q_SIGNALS:
    void fileChanged();
    void changed();
    void scrolled();
    void scrolledByUser();
    void placeChanged();
    void menuWanted(QPointF at);

protected:
    void componentComplete() override;
    void geometryChange(const QRectF& now, const QRectF& before) override;
    QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData* data) override;
    void keyPressEvent(QKeyEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void mouseUngrabEvent() override;
    void wheelEvent(QWheelEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;

private:
    struct Entry {
        std::uint64_t begin = 0;
        std::size_t text = 0;  // its place in the text of `layouts_`
        std::size_t size = 0;  // without the mark of a line that is cut
        std::uint64_t end = 0; // the next line, or the end of the file
        bool more = false;     // the end is not known yet
        mutable std::optional<std::uint64_t> number;
    };
    enum class Unit : std::uint8_t { Character, Word, Line };
    struct Range {
        std::uint64_t begin;
        std::uint64_t end;
    };

    bool ready() const { return started_ && file_ != nullptr && height() > 0; }
    bool filters() const { return file_->find()->filters(); }
    std::optional<std::uint64_t> lineAfter(std::uint64_t begin) const;
    std::optional<std::uint64_t> lineBefore(std::uint64_t begin) const;
    std::uint64_t lineNear(std::uint64_t offset) const; // that this place shows in
    int screenRows() const;
    // Reads the lines around this one, which becomes the first on the screen.
    void load(std::uint64_t begin);
    void reload(); // with the same first line
    void moveTop(double dy);
    void showEnd();
    void showOffset(std::uint64_t offset, bool middle);
    void saveState() const;
    void restoreState();
    void updateMetrics();
    void updateWidths();
    void scrollChanged();
    void matchesChanged();
    void fileGrew();
    void run(CommandId command);
    void copy(bool primary);

    const Entry* entryOf(std::uint64_t offset) const;
    std::uint64_t offsetOf(std::size_t text) const;
    std::size_t textOf(std::uint64_t offset) const; // clamped to the lines that are loaded
    std::size_t textAt(QPointF point) const;
    Range unitAt(std::size_t text, Unit unit) const;
    void dragTo(QPointF point);
    void moveRows(int rows, bool select);
    std::uint64_t stepped(bool forward, bool word) const;

    QPointer<LargeFile> file_;
    TextLayouts layouts_;
    std::vector<Entry> entries_; // line i of the text
    BlockId top_;
    bool filtered_ = false; // the lines are those of the search
    double hidden_ = 0;
    double canvas_ = 0;
    double scroll_x_ = 0;
    std::uint64_t anchor_ = 0;
    std::uint64_t caret_ = 0;
    double wanted_x_ = -1;

    QFont font_;
    bool started_ = false;
    bool wrap_ = false;
    bool line_numbers_ = true;
    double top_inset_ = 0;
    double bottom_inset_ = 0;
    double gutter_width_ = 0;
    int digits_ = 0;
    QColor text_color_ = Qt::black;
    QColor caret_color_ = Qt::black;
    QColor selection_color_ = Qt::lightGray;
    QColor current_line_color_ = Qt::transparent;
    QColor match_color_ = Qt::yellow;
    QColor match_border_color_ = Qt::black;
    QColor gutter_color_ = Qt::gray;

    QVariantAnimation wheel_glide_;
    double wheel_done_ = 0;
    double wheel_target_ = 0;
    std::optional<Range> drag_origin_;
    Unit drag_unit_ = Unit::Character;
    QPointF drag_point_;
    QTimer drag_scroll_;
    QPointF last_double_click_{-100, -100};
    qulonglong last_double_click_time_ = 0;
};

} // namespace ord
