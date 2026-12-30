// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "pdf_viewer.h"

#include "core/search.h"

#include <QLocale>

#include <algorithm>
#include <cmath>
#include <utility>

namespace ord {

using namespace Qt::StringLiterals;

namespace {

constexpr std::size_t most_matches = 20'000;
constexpr int pages_at_once = 16;
constexpr double zoom_step = 1.25;

} // namespace

std::vector<Pdf::Rect> pdf_areas(const Pdf::Text& text, int begin, int end) {
    std::vector<Pdf::Rect> all;
    end = std::min(end, static_cast<int>(text.areas.size()));
    for (int i = std::max(begin, 0); i < end; ++i) {
        const Pdf::Rect& area = text.areas[static_cast<std::size_t>(i)];
        if (area.isEmpty()) {
            continue;
        }
        if (!all.empty()) {
            Pdf::Rect& last = all.back();
            const float height = std::min(last.bottom - last.top, area.bottom - area.top);
            const float shared = std::min(last.bottom, area.bottom) - std::max(last.top, area.top);
            if (shared > height * 0.5F && area.left > last.left - height &&
                area.left < last.right + (height * 4)) {
                last = {.left = std::min(last.left, area.left),
                        .top = std::min(last.top, area.top),
                        .right = std::max(last.right, area.right),
                        .bottom = std::max(last.bottom, area.bottom)};
                continue;
            }
        }
        all.push_back(area);
    }
    return all;
}

// ---------------------------------------------------------------- find

void PdfFind::setText(const QString& text) {
    if (text != text_) {
        text_ = text;
        Q_EMIT queryChanged();
        search();
    }
}

void PdfFind::setMatchCase(bool on) {
    if (on != match_case_) {
        match_case_ = on;
        Q_EMIT queryChanged();
        search();
    }
}

void PdfFind::setRegex(bool on) {
    if (on != regex_) {
        regex_ = on;
        Q_EMIT queryChanged();
        search();
    }
}

void PdfFind::setWords(bool on) {
    if (on != words_) {
        words_ = on;
        Q_EMIT queryChanged();
        search();
    }
}

void PdfFind::openBar() {
    if (!std::exchange(open_, true)) {
        Q_EMIT openChanged();
        search();
    }
    Q_EMIT focusWanted();
}

void PdfFind::close() {
    if (std::exchange(open_, false)) {
        background_.stop();
        running_ = false;
        matches_.clear();
        current_ = -1;
        Q_EMIT openChanged();
        Q_EMIT matchesChanged();
    }
}

void PdfFind::search() {
    background_.stop();
    matches_.clear();
    current_ = -1;
    running_ = any_text_ = more_ = failed_ = false;
    status_.clear();
    if (open_ && !text_.isEmpty() && viewer_->pdf() != nullptr) {
        std::string pattern = text_.toStdString();
        if (!regex_) { // the text as it is
            for (std::size_t at = pattern.find("\\E"); at != std::string::npos;
                 at = pattern.find("\\E", at + 7)) {
                pattern.replace(at, 2, R"(\E\\E\Q)");
            }
            pattern = "\\Q" + pattern + "\\E";
        }
        if (words_) {
            pattern = "(?<!\\w)(?:" + pattern + ")(?!\\w)";
        }
        const auto compiled =
            Pattern::compile({.text = pattern, .match_case = match_case_, .regex = true});
        if (!compiled) {
            status_ = QString::fromStdString(compiled.error());
            failed_ = true;
        } else {
            running_ = true;
            tell();
            look(0, pattern, false);
        }
    }
    Q_EMIT statusChanged();
    Q_EMIT matchesChanged();
}

void PdfFind::look(int page, const std::string& pattern, bool any_text) {
    background_.run(
        this,
        [pdf = viewer_->pdf(), page, pattern, match_case = match_case_, regex = regex_,
         left =
             most_matches - std::min(matches_.size(), most_matches)](const std::stop_token& stop) {
            Batch batch;
            const auto compiled =
                Pattern::compile({.text = pattern, .match_case = match_case, .regex = true});
            const int count = static_cast<int>(pdf->pages().size());
            for (int i = page; compiled && i < std::min(count, page + pages_at_once); ++i) {
                if (stop.stop_requested()) {
                    break;
                }
                const auto text = pdf->text(i);
                batch.any_text = batch.any_text || !text->text.empty();
                std::string content = text->text;
                if (!regex) { // words can go on in the next line
                    std::ranges::replace(content, '\n', ' ');
                }
                const Matches found = compiled->find_all(
                    Text(content), left - std::min(left, batch.matches.size()), stop);
                for (const Match& match : found.list) {
                    const auto character = [&](std::size_t offset) {
                        return static_cast<int>(std::ranges::lower_bound(text->begins, offset) -
                                                text->begins.begin());
                    };
                    const PdfRange range{
                        .page = i, .begin = character(match.begin), .end = character(match.end)};
                    if (range.begin < range.end) {
                        batch.matches.push_back(
                            {.range = range, .areas = pdf_areas(*text, range.begin, range.end)});
                    }
                }
                batch.more = batch.more || found.more;
            }
            return batch;
        },
        [this, page, pattern, any_text](Batch batch) {
            any_text_ = any_text || batch.any_text;
            more_ = more_ || batch.more;
            matches_.insert(matches_.end(), std::make_move_iterator(batch.matches.begin()),
                            std::make_move_iterator(batch.matches.end()));
            running_ = page + pages_at_once < viewer_->pages() && !more_;
            // The first one from the page that shows, or the first one of all
            if (current_ < 0 && !matches_.empty()) {
                const auto from = std::ranges::find_if(matches_, [this](const PdfMatch& each) {
                    return each.range.page >= viewer_->currentPage() - 1;
                });
                if (from != matches_.end() || !running_) {
                    current_ =
                        from != matches_.end() ? static_cast<int>(from - matches_.begin()) : 0;
                    Q_EMIT matchWanted();
                }
            }
            tell();
            Q_EMIT matchesChanged();
            if (running_) {
                look(page + pages_at_once, pattern, any_text_);
            }
        });
}

void PdfFind::tell() {
    const QLocale locale;
    if (matches_.empty()) {
        status_ = running_ ? tr("Searching…") : any_text_ ? tr("Not found") : tr("No text to find");
    } else {
        const QString count =
            locale.toString(qulonglong{matches_.size()}) + (running_ || more_ ? u"+"_s : QString());
        status_ = current_ >= 0 ? tr("%1 of %2").arg(locale.toString(current_ + 1), count) : count;
    }
    Q_EMIT statusChanged();
}

void PdfFind::step(int by) {
    const int count = static_cast<int>(matches_.size());
    if (count > 0) {
        current_ = current_ < 0 ? 0 : (current_ + by + count) % count;
        tell();
        Q_EMIT matchWanted();
    }
}

// ---------------------------------------------------------------- viewer

PdfViewer::PdfViewer(std::filesystem::path file, QObject* parent, bool /*waits*/)
    : Viewer(parent), file_(std::move(file)), find_(this) {}

PdfViewer::PdfViewer(std::filesystem::path file, QObject* parent)
    : PdfViewer(std::move(file), parent, true) {
    startMarks();
    open({});
}

PdfViewer::PdfViewer(std::filesystem::path file, QObject* parent,
                     std::shared_ptr<const std::string> recovered, const FileStamp& stamp)
    : PdfViewer(std::move(file), parent, true) {
    recovered_ = std::move(recovered);
    startMarks();
    open({});
    stamp_ = stamp; // so that the next save sees what other programs did
}

void PdfViewer::startMarks() {
    marks_ = std::make_unique<PdfMarks>(nullptr);
    connect(marks_.get(), &PdfMarks::changed, this, &Viewer::modifiedChanged);
    connect(marks_.get(), &PdfMarks::edited, this, &PdfViewer::showEdits);
}

// ---------------------------------------------------------------- annotations

// PDFium opens the file again with its changes. That takes a moment, and only the last state
// counts.
void PdfViewer::showEdits() {
    if (shows_edits_) {
        edits_wait_ = true;
        return;
    }
    auto shown = marks_->shown();
    if (!shown || pdf_ == nullptr) {
        return;
    }
    shows_edits_ = true;
    edits_wait_ = false;
    editing_.run(
        this,
        [bytes = std::move(shown->bytes), change = std::move(shown->change)](
            const std::stop_token& /*stop*/) { return Pdf::open(bytes, change).value_or(nullptr); },
        [this, edit = shown->edit, pages = std::move(shown->pages)](std::shared_ptr<Pdf> pdf) {
            shows_edits_ = false;
            if (pdf != nullptr && pdf->pages().size() == pdf_->pages().size()) {
                pdf_ = std::move(pdf);
                shown_edit_ = edit;
                shown_pages_ = pages;
                Q_EMIT annotated();
            }
            if (edits_wait_) {
                showEdits();
            }
        });
}

std::uint64_t PdfViewer::editOf(int page) const {
    const auto found = shown_pages_.find(page);
    return found != shown_pages_.end() ? found->second : 0;
}

void PdfViewer::saved(const std::filesystem::path& file) {
    file_ = file;
    stamp_ = stamp_of(file_);
    std::error_code error;
    size_ = std::filesystem::file_size(file_, error);
    recovered_.reset();
    if (marks_ != nullptr) {
        marks_->saved(file_, stamp_);
    }
    Q_EMIT changed();
}

void PdfViewer::revert() {
    if (isModified()) {
        recovered_.reset();
        open(password_);
    }
}

PdfViewer::Opener PdfViewer::opener() const {
    if (recovered_ != nullptr) {
        return [bytes = recovered_](const std::string& /*password*/, const std::stop_token&) {
            auto pdf = Pdf::open(bytes, PdfFile::Update());
            return pdf ? Opened{.pdf = std::move(*pdf), .error = {}, .trouble = {}}
                       : Opened{.pdf = nullptr, .error = pdf.error(), .trouble = {}};
        };
    }
    return [file = file_](const std::string& password, const std::stop_token& /*stop*/) {
        auto pdf = Pdf::open(file, password);
        return pdf ? Opened{.pdf = std::move(*pdf), .error = {}, .trouble = {}}
                   : Opened{.pdf = nullptr, .error = pdf.error(), .trouble = {}};
    };
}

void PdfViewer::open(const std::string& password) {
    const FileStamp stamp = stamp_of(file_);
    std::error_code error;
    const std::uint64_t size = std::filesystem::file_size(file_, error);
    if (recovered_ == nullptr) {
        stamp_ = stamp;
    }
    busy_ = true;
    background_.run(
        this,
        [open = opener(), password](const std::stop_token& stop) { return open(password, stop); },
        [this, password, size](Opened opened) {
            busy_ = false;
            if (opened.pdf != nullptr) {
                editing_.stop();
                shows_edits_ = edits_wait_ = false;
                shown_pages_.clear();
                static std::uint64_t last_number = 0;
                file_number_ = ++last_number;
                size_ = size;
                pdf_ = std::move(opened.pdf);
                password_ = password;
                locked_ = wrong_password_ = false;
                trouble_.clear();
                position_.page = std::clamp(position_.page, 0, pages() - 1);
                if (marks_ != nullptr) {
                    marks_->read(file_, password_, recovered_);
                }
                Q_EMIT changed();
                find_.search();
                return;
            }
            if (opened.error == Pdf::Error::NeedsPassword && !isModified()) {
                pdf_ = nullptr;
                wrong_password_ = !password.empty() && locked_;
                locked_ = true;
            } else if (pdf_ != nullptr) {
                return; // another program writes it now. The pages before stay.
            } else {
                trouble_ = !opened.trouble.isEmpty() ? opened.trouble
                           : opened.error == Pdf::Error::NoLibrary
                               ? tr("Ord needs the library PDFium to show this file.")
                               : tr("This file is damaged, or it is not a PDF.");
            }
            Q_EMIT changed();
        });
    Q_EMIT changed();
}

void PdfViewer::unlock(const QString& password) {
    if (!password.isEmpty() && !busy_) {
        open(password.toStdString());
    }
}

void PdfViewer::checkDisk() {
    const FileStamp now = stamp_of(file_);
    // Annotations that are not saved stay, and the next save asks.
    if (now != FileStamp{} && now != stamp_ && !isModified()) {
        open(password_);
    }
}

bool PdfViewer::run(CommandId command) {
    if (marks_ != nullptr && marks_->run(command)) {
        return true;
    }
    switch (command) {
    case CommandId::Save:
    case CommandId::Revert:
        return !isModified();
    case CommandId::SaveAs:
        return marks_ == nullptr;
    case CommandId::ZoomIn:
        Q_EMIT zoomWanted(zoom_step);
        return true;
    case CommandId::ZoomOut:
        Q_EMIT zoomWanted(1 / zoom_step);
        return true;
    case CommandId::ZoomReset:
        Q_EMIT zoomWanted(0);
        return true;
    case CommandId::Copy:
        Q_EMIT copyWanted();
        return true;
    case CommandId::SelectAll:
        Q_EMIT allWanted();
        return true;
    case CommandId::Find:
    case CommandId::Replace:
        find_.openBar();
        return true;
    case CommandId::FindNext:
        find_.isOpen() ? find_.next() : find_.openBar();
        return true;
    case CommandId::FindPrevious:
        find_.isOpen() ? find_.previous() : find_.openBar();
        return true;
    default:
        return Viewer::run(command);
    }
}

Picker::LineAnswer PdfViewer::goToLine(QStringView text) {
    if (pages() == 0) {
        return {};
    }
    if (text.trimmed().isEmpty()) {
        return {.message = tr("Type a page from 1 to %1").arg(pages())};
    }
    bool right = false;
    const int page = text.trimmed().toInt(&right);
    if (!right || page < 1 || page > pages()) {
        return {.message = tr("Not a page from 1 to %1").arg(pages()), .failed = true};
    }
    show(page - 1, 0);
    return {.message = tr("Page %1").arg(page)};
}

std::function<void()> PdfViewer::placeKeeper() {
    return [self = QPointer(this), position = position_] {
        if (self != nullptr) {
            self->position_ = position;
            Q_EMIT self->placeWanted();
        }
    };
}

// The page, the zoom, and the place in the page, in units of a thousandth
std::optional<Place> PdfViewer::placeToKeep() const {
    if (pdf_ == nullptr) {
        return std::nullopt;
    }
    return Place{.anchor = static_cast<std::uint64_t>(position_.page),
                 .caret = static_cast<std::uint64_t>(std::lround(position_.zoom * 1000)),
                 .top =
                     static_cast<std::uint64_t>(std::max(0L, std::lround(position_.top * 1000)))};
}

void PdfViewer::returnTo(const Place& place) {
    position_ = {.page = static_cast<int>(std::min<std::uint64_t>(place.anchor, 1'000'000)),
                 .top = static_cast<double>(std::min<std::uint64_t>(place.top, 100'000'000)) / 1000,
                 .left = 0,
                 .zoom = std::clamp(static_cast<double>(place.caret) / 1000, 0.1, 20.0)};
    Q_EMIT placeWanted();
}

void PdfViewer::moveTo(const Position& position, int current_page) {
    position_ = position;
    if (std::exchange(current_page_, current_page) != current_page) {
        Q_EMIT moved();
    }
}

void PdfViewer::show(int page, double top) {
    position_.page = std::clamp(page, 0, std::max(0, pages() - 1));
    position_.top = top;
    Q_EMIT placeWanted();
}

QString PdfViewer::sizeText() const {
    return QLocale().formattedDataSize(static_cast<qint64>(size_), 1, QLocale::DataSizeSIFormat);
}

} // namespace ord
