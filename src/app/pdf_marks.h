// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "background.h"
#include "commands.h"
#include "viewer.h"

#include "core/pdf_annotations.h"

#include <QColor>
#include <QFont>
#include <QObject>
#include <QVariantList>
#include <QtQmlIntegration/qqmlintegration.h>

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace ord {

// The annotations of the PDF that shows, with the tools for them. Only a save writes them.
class PdfMarks : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the file")
    Q_PROPERTY(bool open READ isOpen WRITE setOpen NOTIFY changed FINAL) // the bar
    Q_PROPERTY(ord::PdfMarks::Tool tool READ tool NOTIFY changed FINAL)
    Q_PROPERTY(int count READ count NOTIFY changed FINAL)
    // Why Ord does not change this file, or empty
    Q_PROPERTY(QString reason READ reason NOTIFY changed FINAL)
    Q_PROPERTY(bool isSigned READ isSigned NOTIFY changed FINAL)
    // For the selected annotation, or for the next one
    Q_PROPERTY(int color READ color WRITE setColor NOTIFY changed FINAL)
    Q_PROPERTY(QVariantList colors READ colors NOTIFY changed FINAL)
    Q_PROPERTY(bool canColor READ canColor NOTIFY changed FINAL)
    Q_PROPERTY(double textSize READ textSize WRITE setTextSize NOTIFY changed FINAL)
    Q_PROPERTY(bool sizes READ hasSizes NOTIFY changed FINAL)
    Q_PROPERTY(double penWidth READ penWidth WRITE setPenWidth NOTIFY changed FINAL)
    Q_PROPERTY(bool widths READ hasWidths NOTIFY changed FINAL)
    Q_PROPERTY(bool selected READ hasSelected NOTIFY changed FINAL)
    Q_PROPERTY(bool canDelete READ canDelete NOTIFY changed FINAL)
    Q_PROPERTY(QString selectedName READ selectedName NOTIFY changed FINAL) // for screen readers
    // The card of a note
    Q_PROPERTY(bool cardOpen READ isCardOpen NOTIFY changed FINAL)
    Q_PROPERTY(QString cardAuthor READ cardAuthor NOTIFY changed FINAL)
    Q_PROPERTY(QVariantList cardReplies READ cardReplies NOTIFY changed FINAL)
    Q_PROPERTY(QString cardReason READ cardReason NOTIFY changed FINAL)
    // The text box in which the user types
    Q_PROPERTY(bool typing READ isTyping NOTIFY typingChanged FINAL)
    Q_PROPERTY(QColor typingColor READ typingColor NOTIFY changed FINAL)
    Q_PROPERTY(QFont typingFont READ typingFont NOTIFY changed FINAL)

public:
    enum Tool : std::uint8_t { NoTool, Highlight, Underline, Strikethrough, Note, TextBox, Pen };
    Q_ENUM(Tool)
    static constexpr std::array<float, 6> text_sizes{10, 12, 14, 18, 24, 36};
    static constexpr std::array<float, 3> pen_widths{1.5F, 3, 6};
    // The bytes of a larger file stay in memory only while they are necessary.
    static constexpr std::size_t small_file = std::size_t{16} * 1024 * 1024;
    static constexpr std::size_t most_to_recover = std::size_t{50} * 1024 * 1024;

    explicit PdfMarks(QObject* parent = nullptr);

    // Reads the annotations in the background. Those before are gone. `recovered` is the content
    // of a copy from before a crash.
    void read(const std::filesystem::path& file, const std::string& password,
              std::shared_ptr<const std::string> recovered = nullptr);
    void forget();

    bool isOpen() const { return open_; }
    void setOpen(bool open);
    Tool tool() const { return tool_; }
    void setTool(Tool tool);
    // A click on the button of the tool. It marks the text that is selected.
    Q_INVOKABLE void choose(ord::PdfMarks::Tool tool);
    bool run(CommandId command);
    // The view says it.
    void setTextSelected(bool selected) { text_selected_ = selected; }
    // Goes one step back, for the Escape key. False if there is nothing to leave.
    Q_INVOKABLE bool leave();

    int count() const;
    std::optional<PdfLimit> limit() const { return limit_; }
    QString reason() const;
    bool isSigned() const { return limit_ == PdfLimit::Signed; }
    int color() const;
    void setColor(int color);
    QVariantList colors() const;
    bool canColor() const;
    double textSize() const;
    void setTextSize(double size);
    Q_INVOKABLE void stepTextSize(int by);
    bool hasSizes() const;
    double penWidth() const;
    void setPenWidth(double width);
    bool hasWidths() const;
    Q_INVOKABLE void useLast(int color, double size, double width);

    // ---------------- annotations

    const std::vector<PdfAnnotation>& all() const { return file_ ? file_->all() : light_; }
    const PdfAnnotation* find(std::uint32_t id) const;
    std::uint32_t selectedId() const { return selected_; }
    const PdfAnnotation* selected() const { return find(selected_); }
    bool hasSelected() const { return selected() != nullptr; }
    bool canDelete() const;
    QString selectedName() const;
    static QString nameOf(const PdfAnnotation& annotation);
    void select(std::uint32_t id);
    void selectNext(int by);
    Q_INVOKABLE void remove(); // the selected one

    void mark(PdfAnnotation::Kind kind, const std::vector<PdfAnnotations::Mark>& marks);
    void addNote(int page, PdfPoint center);
    void addTextBox(int page, PdfPoint corner, float width); // and types in it
    void draw(int page, const std::vector<PdfPoint>& points);
    // While the pointer drags. All until endDrag() is one step for undo.
    void beginDrag();
    void dragTo(PdfPoint corner);        // of the selected one
    void widen(float left, float right); // the selected text box
    void endDrag();
    bool isDragging() const { return drags_; }
    void nudge(float dx, float dy);

    void openCard(std::uint32_t id);
    bool isCardOpen() const { return find(card_) != nullptr; }
    std::uint32_t cardId() const { return card_; }
    QString cardAuthor() const;
    Q_INVOKABLE QString cardText() const;
    QVariantList cardReplies() const;
    QString cardReason() const;
    Q_INVOKABLE void writeCard(const QString& text);
    Q_INVOKABLE void closeCard();

    void typeIn(std::uint32_t id); // a text box
    bool isTyping() const { return find(typing_) != nullptr; }
    std::uint32_t typingId() const { return typing_; }
    Q_INVOKABLE QString typedText() const;
    Q_INVOKABLE void type(const QString& text);
    Q_INVOKABLE void endTyping();
    QColor typingColor() const;
    QFont typingFont() const;

    void undo();
    void redo();

    // ---------------- file

    bool isModified() const;
    FileStamp stamp() const { return stamp_; }
    // The user goes on typing after a save, as a new step.
    void cutStep();
    Viewer::Saver saver();
    void saved(const std::filesystem::path& file, const FileStamp& stamp);
    // Nothing if it is too large
    std::function<std::string()> keeper() const;

    // What to show: the file with its changes. `edit` counts them.
    struct Shown {
        std::shared_ptr<const std::string> bytes;
        PdfFile::Update change;
        std::uint64_t edit = 0;
        std::map<int, std::uint64_t> pages; // the last edit of each page
    };
    std::optional<Shown> shown() const;
    std::uint64_t edit() const { return edit_; }

Q_SIGNALS:
    void changed(); // anything of the above
    void typingChanged();
    void edited();                                  // the pages have to show again
    void markWanted(ord::PdfAnnotation::Kind kind); // of the selected text
    // The box stays on the screen until the page shows it.
    void typingEnds(int page, const ord::Pdf::Rect& area);
    void placeWanted(); // the selected annotation should be on the screen
    void focusWanted(); // the keyboard goes back to the pages
    void lastChanged(int color, double size, double width);

private:
    void countTool(const char* tool) const;
    struct Read {
        std::optional<PdfAnnotations> file;
        std::vector<PdfAnnotation> light;
        std::optional<PdfLimit> limit;
        FileStamp stamp;
    };
    static Read readFile(const std::filesystem::path& file, const std::string& password,
                         std::shared_ptr<const std::string> bytes, bool all);
    // Runs it now, or as soon as the file is in memory. Not at all if Ord does not change it.
    void change(std::function<std::vector<int>(PdfAnnotations& file)> what);
    void apply(const std::function<std::vector<int>(PdfAnnotations& file)>& what);
    void showBox(std::uint32_t id, const QString& text, float size, float left, float right);
    bool isEmptyDraft() const;
    void endWriting();

    std::filesystem::path path_;
    std::string password_;
    std::shared_ptr<const std::string> recovered_;
    std::optional<PdfAnnotations> file_;
    std::vector<PdfAnnotation> light_; // while the file is not in memory
    std::optional<PdfLimit> limit_;
    FileStamp stamp_;
    bool reading_ = false;
    std::vector<std::function<std::vector<int>(PdfAnnotations& file)>> waiting_;

    bool open_ = false;
    Tool tool_ = NoTool;
    int color_ = 0;
    float size_ = 14;
    float width_ = 3;
    std::uint32_t selected_ = 0;
    std::uint32_t card_ = 0;
    std::uint32_t typing_ = 0;
    std::uint32_t last_typing_ = 0;          // that typingChanged() has told
    bool writes_ = false;                    // a step is open for the card or the text box
    std::optional<std::string> text_before_; // nothing if this step made the annotation
    bool drags_ = false;
    bool text_selected_ = false;

    std::uint64_t edit_ = 0;
    std::map<int, std::uint64_t> page_edits_;
    std::uint64_t saved_state_ = 0;
    std::uint64_t saving_state_ = 0;
    std::uint64_t state_before_ = 0; // of the step that is open
    Background background_;
};

} // namespace ord
