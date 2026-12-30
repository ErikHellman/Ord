// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "commands.h"
#include "core/brackets.h"
#include "core/edit_commands.h"
#include "core/utf16_index.h"
#include "document.h"
#include "git_file.h"
#include "picker.h"
#include "search.h"
#include "text_layouts.h"

#include <QColor>
#include <QFont>
#include <QPointer>
#include <QQuickItem>
#include <QTimer>
#include <QVariantAnimation>
#include <qqmlregistration.h>

#include <atomic>
#include <memory>

namespace ord {

// Shows and edits one document. Only the visible lines are converted to UTF-16, laid out and
// given to the scene graph.
//
// The scroll position is the first visible block and the part of it that is hidden, not a
// height from the start of the text. So wrapped lines need no layout until they are visible.
class EditorView : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(ord::Document* document READ document WRITE setDocument NOTIFY documentChanged FINAL)
    Q_PROPERTY(QFont font READ font WRITE setFont NOTIFY fontChanged FINAL)
    Q_PROPERTY(bool wrap READ wrap WRITE setWrap NOTIFY wrapChanged FINAL)
    // Return, Tab, Backspace and paste know the lists, quotes and links of Markdown.
    Q_PROPERTY(bool smartMarkdown MEMBER smart_markdown_ NOTIFY smartMarkdownChanged FINAL)
    Q_PROPERTY(
        bool lineNumbers READ lineNumbers WRITE setLineNumbers NOTIFY lineNumbersChanged FINAL)
    // The matches of this search are marked, and its current match is shown.
    Q_PROPERTY(ord::Search* search READ search WRITE setSearch NOTIFY searchChanged FINAL)
    // Marks for lines that differ from the last commit, and the people who wrote the lines
    Q_PROPERTY(ord::GitFile* git READ git WRITE setGit NOTIFY gitChanged FINAL)
    Q_PROPERTY(
        bool changeMarks READ changeMarks WRITE setChangeMarks NOTIFY changeMarksChanged FINAL)
    // The change whose old lines show, or -1
    Q_PROPERTY(
        int shownChange READ shownChange WRITE setShownChange NOTIFY shownChangeChanged FINAL)
    // The line whose commit shows, or -1
    Q_PROPERTY(int cardLine READ cardLine WRITE setCardLine NOTIFY cardLineChanged FINAL)
    Q_PROPERTY(double blameWidth READ blameWidth NOTIFY scrolled FINAL)
    Q_PROPERTY(double textLeft READ textLeft NOTIFY scrolled FINAL)
    Q_PROPERTY(QColor addedColor MEMBER added_color_ NOTIFY colorsChanged FINAL)
    Q_PROPERTY(QColor changedColor MEMBER changed_color_ NOTIFY colorsChanged FINAL)
    Q_PROPERTY(QColor deletedColor MEMBER deleted_color_ NOTIFY colorsChanged FINAL)
    // Parts at the edges that bars cover. The text can scroll out from under them.
    Q_PROPERTY(double topInset MEMBER top_inset_ WRITE setTopInset NOTIFY topInsetChanged FINAL)
    Q_PROPERTY(double bottomInset MEMBER bottom_inset_ WRITE setBottomInset NOTIFY
                   bottomInsetChanged FINAL)
    Q_PROPERTY(QColor textColor MEMBER text_color_ NOTIFY colorsChanged FINAL)
    // Of the kinds from Keyword to Escape
    Q_PROPERTY(QList<QColor> syntaxColors MEMBER syntax_colors_ NOTIFY colorsChanged FINAL)
    Q_PROPERTY(QColor caretColor MEMBER caret_color_ NOTIFY colorsChanged FINAL)
    Q_PROPERTY(QColor selectionColor MEMBER selection_color_ NOTIFY colorsChanged FINAL)
    Q_PROPERTY(QColor currentLineColor MEMBER current_line_color_ NOTIFY colorsChanged FINAL)
    Q_PROPERTY(QColor matchColor MEMBER match_color_ NOTIFY colorsChanged FINAL)
    Q_PROPERTY(QColor matchBorderColor MEMBER match_border_color_ NOTIFY colorsChanged FINAL)
    // The line numbers of the carets other than the main one
    Q_PROPERTY(QColor caretLineColor MEMBER caret_line_color_ NOTIFY colorsChanged FINAL)
    // 0: nothing moves. 1: only fades. 2: all.
    Q_PROPERTY(int motion READ motion WRITE setMotion NOTIFY motionChanged FINAL)
    Q_PROPERTY(QColor gutterColor MEMBER gutter_color_ NOTIFY colorsChanged FINAL)
    // For a scroll bar: the line at the top and the visible lines, as parts of all lines.
    Q_PROPERTY(double scrollPosition READ scrollPosition NOTIFY scrolled FINAL)
    Q_PROPERTY(double visiblePart READ visiblePart NOTIFY scrolled FINAL)
    Q_PROPERTY(double topLine READ topLine NOTIFY scrolled FINAL)
    // For the status bar: "Ln 12, Col 5", or the length of the selection in place of the column
    Q_PROPERTY(QString place READ placeText NOTIFY selectionChanged FINAL)
    Q_PROPERTY(int caretCount READ caretCount NOTIFY selectionChanged FINAL)
    // Shift+Up and Shift+Down add carets
    Q_PROPERTY(bool multiLine READ multiLine WRITE setMultiLine NOTIFY multiLineChanged FINAL)

public:
    explicit EditorView(QQuickItem* parent = nullptr);
    ~EditorView() override;

    Document* document() const { return document_; }
    void setDocument(Document* document);
    // Shows a text in a document of its own. For tests.
    void setText(Text text);

    const TextBuffer& buffer() const { return document_->buffer(); }
    const Text& text() const { return layouts_.text(); }

    // The main caret. The other ones are only in selections().
    std::size_t caret() const { return carets_[primary_].caret; }
    std::size_t anchor() const { return carets_[primary_].anchor; }
    Selections selections() const;
    void setCaret(std::size_t offset, bool select = false);
    void setSelections(const Selections& selections, std::size_t primary);

    QString placeText() const;
    int caretCount() const { return static_cast<int>(carets_.size()); }
    bool multiLine() const { return multi_line_; }
    // Off goes back to one caret.
    Q_INVOKABLE void setMultiLine(bool on);
    // Selections and scroll position, to come back to later
    ViewState viewState() const;
    // The caret comes to the middle.
    void showSelection();
    void showState(const ViewState& state);
    // "42" or "42:7". Gives what to show in the picker.
    Picker::LineAnswer goToLine(QStringView text);
    Q_INVOKABLE void showPlace(int line, int column) {
        goTo(static_cast<std::size_t>(line), static_cast<std::size_t>(column));
    }
    void goTo(std::size_t line, std::size_t column);
    // One of the commands that change text or carets.
    void run(CommandId command);

    // For screen readers
    const Utf16Index& utf16() const;
    enum class Around : std::uint8_t { Character, Word, Sentence, Row, Line };
    // The part of the text at a place, from its first to after its last byte. A row and a line
    // have their line break.
    std::pair<std::size_t, std::size_t> textAround(std::size_t offset, Around part) const;
    void replaceText(std::size_t begin, std::size_t end, const QString& with);
    // Nothing for a character that is far outside of the view
    std::optional<QRectF> characterRect(std::size_t offset) const;
    std::size_t offsetAt(QPointF point) const { return placeAt(point).offset; }
    void showOffset(std::size_t offset);

    double scrollY() const; // exact if no line wraps
    void scrollTo(double x, double y);
    void scrollBy(double dx, double dy);
    Q_INVOKABLE void scrollToPart(double position);
    // The line at the top, and the part of it that is hidden
    double topLine() const;
    Q_INVOKABLE void showLine(double line);
    double scrollPosition() const;
    double visiblePart() const;
    double lineHeight() const { return layouts_.rowHeight(); }
    // What hides, for tests
    const Folded& foldedLines() const { return layouts_.folded(); }
    double textLeft() const { return gutter_width_; }

    // Number of the last edit, and of the last edit that is in the scene graph. The
    // second one is written by the render thread. 0 means no document yet.
    std::uint64_t revision() const { return revision_; }
    std::uint64_t drawnRevision() const { return drawn_revision_.load(); }

    QFont font() const { return font_; }
    void setFont(const QFont& font);
    bool wrap() const { return wrap_; }
    void setWrap(bool wrap);
    // QML has set all properties. A font takes milliseconds to load, so nothing uses one before.
    // Code that makes a view without QML calls this.
    void start();
    int motion() const { return motion_; }
    void setMotion(int motion);
    bool lineNumbers() const { return line_numbers_; }
    void setLineNumbers(bool shown);
    void setTopInset(double inset);
    void setBottomInset(double inset);
    Search* search() const { return search_; }
    void setSearch(Search* search);

    GitFile* git() const { return git_; }
    void setGit(GitFile* git);
    bool changeMarks() const { return change_marks_; }
    void setChangeMarks(bool shown);
    int shownChange() const { return shown_change_; }
    void setShownChange(int change);
    int cardLine() const { return card_line_; }
    void setCardLine(int line);
    double blameWidth() const { return blame_width_; }
    Q_INVOKABLE void goToChange(int change);
    // Its place in the view. Far outside of it for a line that is far away.
    Q_INVOKABLE double lineTop(int line) const;

    QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;

    // Text of another program that is dragged over the view
    Q_INVOKABLE void showDrop(QPointF point);
    Q_INVOKABLE void hideDrop();
    Q_INVOKABLE void drop(QPointF point, const QString& text);

Q_SIGNALS:
    void documentChanged();
    void fontChanged();
    void wrapChanged();
    void lineNumbersChanged();
    void motionChanged();
    void smartMarkdownChanged();
    void topInsetChanged();
    void bottomInsetChanged();
    void searchChanged();
    void gitChanged();
    void changeMarksChanged();
    void shownChangeChanged();
    void cardLineChanged();
    void folded(); // lines hide or show again
    void colorsChanged();
    void scrolled();
    // By the user, and not by the program
    void textInput();
    void menuWanted(QPointF at);
    void scrolledByUser();
    void selectionChanged();
    void multiLineChanged();

protected:
    void componentComplete() override;
    void geometryChange(const QRectF& now, const QRectF& before) override;
    void itemChange(ItemChange change, const ItemChangeData& data) override;
    void updatePolish() override;
    QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData* data) override;

    void keyPressEvent(QKeyEvent* event) override;
    void inputMethodEvent(QInputMethodEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void mouseUngrabEvent() override;
    void wheelEvent(QWheelEvent* event) override;
    void hoverMoveEvent(QHoverEvent* event) override;
    void hoverLeaveEvent(QHoverEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;

private:
    struct Caret : Selection {
        double wanted_x = -1; // kept by up and down, or -1
        // At the end of a wrapped row, and not at the start of the next one.
        bool row_end = false;
    };
    struct Place {
        std::size_t offset = 0;
        bool row_end = false;
    };
    struct RowId {
        BlockId block;
        int row = 0;
        bool operator==(const RowId&) const = default;
    };
    struct TextRange {
        std::size_t begin;
        std::size_t end;
    };
    enum class Unit : std::uint8_t { Character, Word, Line };

    // Document
    void load();
    void restoreState();
    void showTop(std::size_t offset, double hidden);
    void documentEdited(const Text& old, const Change& change);
    void updateMetrics();

    // Screen readers
    void tellEdit(const Text& old, const Change& change);
    void tellCaret();
    void updateSyntax();
    void updateColors();
    void updateWidths();

    // Folding
    bool canFold() const;
    const std::vector<Fold>& foldable() const;
    double arrowRoom() const;
    double arrowLeft() const;
    QRectF badgeRect(BlockId id, double top) const;
    void setFolded(Folded folded);
    // Shows the line of this place. False if it shows already.
    bool reveal(std::size_t offset);
    void toggleFold(std::size_t line);
    void runFold(CommandId command);
    void restoreFolds(const std::vector<Fold>& folds);
    bool clickFold(QPointF point);

    // Git
    void updateColumns();
    void updateBlame();
    void measureBlame();
    double wantedBlameWidth() const;
    QString blameLabel(std::size_t line) const;
    double markRoom() const;
    bool clickMark(QPointF point, std::size_t line);
    void runForGit(CommandId command);

    // Places. All coordinates are in the item.
    RowId rowOf(const Caret& caret) const;
    std::optional<RowId> rowFrom(RowId row, std::ptrdiff_t rows) const;
    Place placeAt(QPointF point) const;
    Place placeInRow(RowId row, double x) const;
    double xOf(const Caret& caret) const; // in the text, without the scroll position
    // The top of a block, or nothing if it is far outside of the view.
    std::optional<double> topOf(BlockId id) const;
    std::optional<QRectF> caretRect(const Caret& caret) const; // without the glide
    QPointF caretPoint() const;
    std::size_t step(std::size_t from, bool forward, Unit unit) const;
    TextRange unitAt(std::size_t offset, Unit unit) const;

    // Carets
    void normalizeCarets();
    template <typename Target>
    void moveCarets(bool select, Target target);
    void moveVertically(std::ptrdiff_t rows, bool select);
    void caretsMoved(QPointF before);
    void replaceSelections(std::string_view with);
    void erase(bool forward, Unit unit);
    // Does what the plan says. A command is an undo step of its own.
    void apply(const EditPlan& plan, bool command);
    bool smartMarkdown() const;
    // Does it if there is a plan.
    bool applied(const std::optional<EditPlan>& plan);
    void newLine();
    void changeCase(CommandId command);
    void addCaret(bool below);
    void updateTabs();
    void selectAll();
    void copy(bool cut);
    void paste(const QString& content);
    void restore(bool redo);
    void offerPrimarySelection() const;
    void dragTo(QPointF point);
    void restartBlink();
    void pulseBracket();
    void showChangedCarets();
    // Colors of the background of rows, for the paint node
    double pulseOf(const QVariantAnimation& pulse) const;
    void ensureCaretVisible() { ensureVisible(carets_[primary_]); }
    void ensureVisible(const Caret& caret);
    void showMatch(const Match& match, bool select);
    void moveTop(double dy);
    void commitComposition();
    void scrollChanged();
    bool handleShortcut(QKeyEvent* event);
    bool handleMotion(QKeyEvent* event);

    QPointer<Document> document_;
    std::unique_ptr<Document> own_document_; // of setText()
    QPointer<Search> search_;
    TextLayouts layouts_;
    std::vector<Caret> carets_{Caret{}}; // ascending, without overlap, never empty
    std::size_t primary_ = 0;
    bool multi_line_ = false;
    int added_carets_ = 0; // with addCaret(): below the first one, or negative above it
    std::uint64_t revision_ = 0;
    std::atomic<std::uint64_t> drawn_revision_ = 0;

    QFont font_;
    QColor text_color_ = Qt::black;
    QList<QColor> syntax_colors_;
    QColor caret_color_ = Qt::black;
    QColor selection_color_ = Qt::lightGray;
    QColor current_line_color_ = Qt::transparent;
    QColor gutter_color_ = Qt::gray;
    QColor caret_line_color_ = Qt::black;
    int motion_ = 2;
    bool started_ = false;
    bool wrap_ = false;
    bool line_numbers_ = false;
    bool smart_markdown_ = true;
    QColor match_color_ = Qt::yellow;
    QColor match_border_color_ = Qt::black;
    double top_inset_ = 0;
    double bottom_inset_ = 0;
    double gutter_width_ = 0;
    int gutter_digits_ = 0;

    mutable Text foldable_text_; // `foldable_` is for this text
    mutable const Language* foldable_language_ = nullptr;
    mutable std::vector<Fold> foldable_;
    int hovered_row_line_ = -1; // the line of the pointer in the gutter

    QPointer<GitFile> git_;
    bool change_marks_ = true;
    int shown_change_ = -1;
    int card_line_ = -1;
    int hovered_line_ = -1;
    bool card_from_pointer_ = false;
    QTimer card_wait_;
    std::vector<QString> blame_labels_; // of the commits
    double blame_wanted_ = 0;
    double blame_width_ = 0; // a part of gutter_width_
    QColor added_color_ = Qt::green;
    QColor changed_color_ = Qt::yellow;
    QColor deleted_color_ = Qt::red;

    BlockId top_;           // the first visible block
    double top_hidden_ = 0; // height of its part above the view
    double top_canvas_ = 0; // its place in the scene graph, which stays while it scrolls
    double scroll_x_ = 0;

    mutable Utf16Index utf16_; // empty until a screen reader asks
    bool telling_ = false;     // about the caret, soon
    std::pair<int, int> told_selection_{-1, -1};

    QString preedit_;
    int preedit_caret_ = 0;

    QVariantAnimation caret_glide_; // from the old caret position (as an offset) to 0
    QVariantAnimation line_glide_;  // the same for the highlight of the current line
    QVariantAnimation wheel_glide_; // the height that is scrolled so far
    double wheel_done_ = 0;
    double wheel_target_ = 0;
    QVariantAnimation blink_;
    QVariantAnimation bracket_pulse_;
    std::optional<BracketPair> bracket_;
    QVariantAnimation line_pulse_; // after a jump to a line
    std::size_t pulse_line_ = 0;   // an offset in it
    std::vector<QRectF> drawn_carets_;
    std::optional<std::size_t> drop_place_;
    QVariantAnimation caret_fade_; // of the carets that are gone
    std::vector<QRectF> gone_carets_;
    QVariantAnimation new_caret_glide_; // from the caret that it was made from
    std::size_t new_caret_ = 0;         // its place
    QVariantAnimation color_fade_;      // from the old syntax colors to the new ones

    // While a mouse button is held
    Unit drag_unit_ = Unit::Character;
    std::optional<TextRange> drag_origin_;
    QPointF drag_point_;
    QTimer drag_scroll_;
    QPointF last_double_click_{-100, -100};
    qulonglong last_double_click_time_ = 0;
};

} // namespace ord
