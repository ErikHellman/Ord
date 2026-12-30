// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "background.h"
#include "pdf_marks.h"
#include "viewer.h"

#include "core/pdf.h"

#include <memory>
#include <optional>
#include <vector>

namespace ord {

class PdfViewer;

// Characters of a page, from `begin` to before `end`
struct PdfRange {
    int page = 0;
    int begin = 0;
    int end = 0;
    bool operator==(const PdfRange&) const = default;
};
struct PdfMatch {
    PdfRange range;
    std::vector<Pdf::Rect> areas; // one for each line
};
// The areas of characters, together where they are in one line
std::vector<Pdf::Rect> pdf_areas(const Pdf::Text& text, int begin, int end);

// Find in all pages. It has the names of Search, so that the same bar shows it.
class PdfFind : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the file")
    Q_PROPERTY(bool open READ isOpen NOTIFY openChanged FINAL)
    Q_PROPERTY(bool replaceOpen READ replaceOpen CONSTANT FINAL)
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY queryChanged FINAL)
    Q_PROPERTY(bool matchCase READ matchCase WRITE setMatchCase NOTIFY queryChanged FINAL)
    Q_PROPERTY(bool regex READ regex WRITE setRegex NOTIFY queryChanged FINAL)
    Q_PROPERTY(bool words READ words WRITE setWords NOTIFY queryChanged FINAL)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged FINAL)
    Q_PROPERTY(bool failed READ failed NOTIFY statusChanged FINAL)

public:
    explicit PdfFind(PdfViewer* viewer) : viewer_(viewer) {}

    bool isOpen() const { return open_; }
    static bool replaceOpen() { return false; }
    QString text() const { return text_; }
    void setText(const QString& text);
    bool matchCase() const { return match_case_; }
    void setMatchCase(bool on);
    bool regex() const { return regex_; }
    void setRegex(bool on);
    bool words() const { return words_; }
    void setWords(bool on);
    QString status() const { return status_; }
    bool failed() const { return failed_; }

    void openBar();
    Q_INVOKABLE void close();
    Q_INVOKABLE void next() { step(1); }
    Q_INVOKABLE void previous() { step(-1); }

    void search(); // again, because the file is new
    // In the order of the pages. Empty while the bar is closed.
    const std::vector<PdfMatch>& matches() const { return matches_; }
    int current() const { return current_; } // or -1

Q_SIGNALS:
    void openChanged();
    void queryChanged();
    void statusChanged();
    void focusWanted();
    void matchesChanged();
    void matchWanted(); // shows the current one

private:
    struct Batch {
        std::vector<PdfMatch> matches;
        bool any_text = false;
        bool more = false; // than Ord shows
    };
    void step(int by);
    void look(int page, const std::string& pattern, bool any_text);
    void tell();

    PdfViewer* viewer_;
    QString text_;
    bool match_case_ = false;
    bool regex_ = false;
    bool words_ = false;
    bool open_ = false;
    QString status_;
    bool failed_ = false;
    std::vector<PdfMatch> matches_;
    int current_ = -1;
    bool running_ = false;
    bool any_text_ = false;
    bool more_ = false;
    Background background_;
};

// A PDF: its pages one below the other
class PdfViewer : public Viewer {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the document")
    Q_PROPERTY(ord::PdfFind* find READ find CONSTANT FINAL)
    Q_PROPERTY(ord::PdfMarks* marks READ marks CONSTANT FINAL) // none for a document
    Q_PROPERTY(bool ready READ isReady NOTIFY changed FINAL)
    Q_PROPERTY(bool locked READ isLocked NOTIFY changed FINAL)
    Q_PROPERTY(bool wrongPassword READ wrongPassword NOTIFY changed FINAL)
    Q_PROPERTY(bool busy READ isBusy NOTIFY changed FINAL)
    // Why it cannot show, or empty
    Q_PROPERTY(QString trouble READ trouble NOTIFY changed FINAL)
    Q_PROPERTY(QString format READ format CONSTANT FINAL)
    Q_PROPERTY(bool office READ isOffice CONSTANT FINAL) // LibreOffice made the PDF
    Q_PROPERTY(int pages READ pages NOTIFY changed FINAL)
    Q_PROPERTY(int number READ currentPage NOTIFY moved FINAL) // from 1
    Q_PROPERTY(QString size READ sizeText NOTIFY changed FINAL)
    Q_PROPERTY(bool mayCopy READ mayCopy NOTIFY changed FINAL)

public:
    explicit PdfViewer(std::filesystem::path file, QObject* parent = nullptr);
    // With a content from before a crash, which is not saved
    PdfViewer(std::filesystem::path file, QObject* parent,
              std::shared_ptr<const std::string> recovered, const FileStamp& stamp);

    QString page() const override { return QStringLiteral("PdfPage.qml"); }
    bool run(CommandId command) override;
    Picker::LineAnswer goToLine(QStringView text) override;
    std::function<void()> placeKeeper() override;
    void checkDisk() override;
    std::optional<Place> placeToKeep() const override;
    void returnTo(const Place& place) override;
    bool isModified() const override {
        return recovered_ != nullptr || (marks_ != nullptr && marks_->isModified());
    }
    Saver saver() override { return marks_ != nullptr ? marks_->saver() : Saver(); }
    void saved(const std::filesystem::path& file) override;
    std::optional<FileStamp> stamp() const override { return stamp_; }
    std::uintmax_t keptSize() const override { return size_; }
    std::function<std::string()> keeper() const override {
        return marks_ != nullptr ? marks_->keeper() : std::function<std::string()>();
    }
    void revert() override;

    PdfFind* find() { return &find_; }
    PdfMarks* marks() const { return marks_.get(); }
    // Of the pages that pdf() shows. It grows when the annotations of the page change.
    std::uint64_t editOf(int page) const;
    std::uint64_t shownEdit() const { return shown_edit_; }
    // Different for each file that any viewer has read. A change does not count.
    std::uint64_t file_number() const { return file_number_; }
    const std::shared_ptr<Pdf>& pdf() const { return pdf_; }
    bool isReady() const { return pdf_ != nullptr; }
    bool isLocked() const { return locked_; }
    bool wrongPassword() const { return wrong_password_; }
    bool isBusy() const { return busy_; }
    QString trouble() const { return trouble_; }
    virtual QString format() const { return QStringLiteral("PDF"); }
    virtual bool isOffice() const { return false; }
    int pages() const { return pdf_ != nullptr ? static_cast<int>(pdf_->pages().size()) : 0; }
    int currentPage() const { return current_page_ + 1; }
    QString sizeText() const;
    bool mayCopy() const { return pdf_ != nullptr && pdf_->may_copy(); }
    Q_INVOKABLE void unlock(const QString& password);

    // Where the view is, which can come and go
    struct Position {
        int page = 0;
        double top = 0;  // in points, of the page at the top of the view
        double left = 0; // in pixels
        double zoom = 1; // of the size at which the widest page fits
        bool operator==(const Position&) const = default;
    };
    const Position& position() const { return position_; }
    // The view has moved there.
    void moveTo(const Position& position, int current_page);
    // Asks the view to go there.
    void show(int page, double top);

Q_SIGNALS:
    void changed();
    void annotated(); // pdf() is new, but only its annotations
    void moved();
    void placeWanted();
    void zoomWanted(double factor); // 0: as wide as the view
    void copyWanted();
    void allWanted();

protected:
    struct Opened {
        std::shared_ptr<Pdf> pdf;
        std::optional<Pdf::Error> error;
        QString trouble; // of a document that became no PDF
    };
    // Runs on another thread.
    using Opener = std::function<Opened(const std::string& password, const std::stop_token& stop)>;
    virtual Opener opener() const;
    const std::filesystem::path& file() const { return file_; }
    // The subclass is complete.
    void start() { open({}); }
    PdfViewer(std::filesystem::path file, QObject* parent, bool waits);

private:
    void open(const std::string& password);
    void startMarks();
    void showEdits();

    std::filesystem::path file_;
    std::unique_ptr<PdfMarks> marks_;
    std::shared_ptr<const std::string> recovered_;
    Background editing_;
    bool shows_edits_ = false; // now, on the other thread
    bool edits_wait_ = false;
    std::uint64_t shown_edit_ = 0;
    std::map<int, std::uint64_t> shown_pages_;
    std::uint64_t file_number_ = 0;
    FileStamp stamp_;
    std::shared_ptr<Pdf> pdf_;
    std::string password_; // only for this window, to read the file again after a change
    bool locked_ = false;
    bool wrong_password_ = false;
    bool busy_ = false;
    QString trouble_;
    std::uint64_t size_ = 0;
    Position position_;
    int current_page_ = 0;
    PdfFind find_;
    Background background_;
};

} // namespace ord
