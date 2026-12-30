// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "document.h"

#include "core/file_kind.h"
#include "count_use.h"
#include "hex_viewer.h"
#include "highlighter.h"
#include "large_file.h"
#include "make_viewer.h"
#include "pdf_viewer.h"
#include "preview.h"
#include "remote_log.h"
#include "remotes.h"

#include "startup_trace.h"
#include "storage.h"

#include <QCoreApplication>
#include <QPointer>

#include <algorithm>
#include <array>
#include <chrono>
#include <fstream>

namespace ord {
namespace {

using namespace std::chrono_literals;

constexpr auto first_frame_wait = 40ms;
constexpr auto recovery_delay = 5s;
constexpr auto recovery_delay_large = 30s;
constexpr std::size_t longest_first_line = 1'000;
constexpr auto disk_delay = 100ms; // other programs write in several steps
constexpr std::size_t lines_above_place = 8;
constexpr std::size_t large_text = 50'000'000;

} // namespace

Document::Document(Storage* storage, QObject* parent)
    : QObject(parent), storage_(storage), highlighter_(new Highlighter(this)) {
    // Before all views, so that they get the colors in their new places.
    connect(this, &Document::edited, highlighter_,
            [this](const Text& /*old*/, const Change& change) {
                highlighter_->edited(text(), change);
            });
    const auto color_all = [this] {
        if (loaded_) {
            highlighter_->setText(text(), *language_);
        }
    };
    connect(this, &Document::loadedChanged, highlighter_, color_all);
    connect(this, &Document::languageChanged, highlighter_, color_all);
    recovery_timer_.setSingleShot(true);
    connect(&recovery_timer_, &QTimer::timeout, this, [this] { keepRecovery(); });
    disk_timer_.setSingleShot(true);
    disk_timer_.setInterval(disk_delay);
    connect(&disk_timer_, &QTimer::timeout, this, &Document::checkDisk);
    if (storage_ != nullptr) {
        connect(&storage_->watch(), &FileWatch::changed, this,
                [this](const std::filesystem::path& folder) {
                    if (!file_.empty() && file_.parent_path() == folder) {
                        disk_timer_.start();
                    }
                });
    }
}

Document::~Document() {
    if (storage_ != nullptr && !file_.empty() && !isRemote()) {
        storage_->watch().remove(file_);
    }
    if (sudo_ && storage_ != nullptr) {
        storage_->remotes().useSudo(place_on_host(file_).host, false);
    }
}

template <typename Work, typename Then>
void Document::inBackground(Work work, Then then) {
    storage_->run(
        [work = std::move(work), then = std::move(then), self = QPointer<Document>(this)] mutable {
            // The pointer is only read on the thread of the document.
            auto result = std::make_shared<decltype(work())>(work());
            QMetaObject::invokeMethod(
                QCoreApplication::instance(),
                [self = std::move(self), then = std::move(then), result] mutable {
                    if (self) {
                        then(*result);
                    }
                },
                Qt::QueuedConnection);
        });
}

// ---------------------------------------------------------------- open

void Document::create(Text text) {
    buffer_ = TextBuffer(std::move(text));
    saved_text_ = {};
    loaded_ = true;
    detectLanguage();
    updateModified();
    Q_EMIT loadedChanged();
    Q_EMIT unusedChanged();
}

void Document::open(const std::filesystem::path& file) {
    setFile(file);
    if (isRemote()) {
        openRemote(false);
        return;
    }
    inBackground([file] { return load_file(file); },
                 [this](const LoadedFile& content) { show(content); });
}

void Document::open(const std::filesystem::path& file, std::future<LoadedFile> content) {
    setFile(file);
    content_ = std::move(content);
    if (content_.wait_for(first_frame_wait) == std::future_status::ready) {
        show(content_.get());
        return;
    }
    // The destructor joins this thread, so `this` stays valid in it.
    waiter_ = std::jthread([this] {
        content_.wait();
        QMetaObject::invokeMethod(this, [this] { show(content_.get()); }, Qt::QueuedConnection);
    });
}

void Document::openLater(const std::filesystem::path& file, bool read_only) {
    waits_ = true;
    waits_read_only_ = read_only;
    setFile(file);
}

void Document::openNow() {
    if (!waits_) {
        return;
    }
    if (isRemote()) {
        if (storage_->hasRemotes() && storage_->remotes().connected(place_on_host(file_).host)) {
            openRemote(false);
        } else if (remote_state_ == Here) {
            setRemoteState(NotConnected);
        }
        return;
    }
    waits_ = false;
    counts_ = false;
    std::error_code error;
    if (waits_read_only_ || (is_large_file(file_) &&
                             std::filesystem::file_size(file_, error) > largest_file_to_edit())) {
        openReadOnly(file_);
    } else {
        open(file_, std::async(std::launch::async, [file = file_] { return load_file(file); }));
    }
}

void Document::openReadOnly(const std::filesystem::path& file) {
    setFile(file);
    openLarge(file, false);
}

void Document::follow(const std::filesystem::path& stream) {
    openLarge(stream, true);
}

void Document::openLarge(const std::filesystem::path& file, bool stream,
                         const std::function<void(LargeFile&)>& prepare) {
    auto text = LargeText::open(file);
    if (!text) {
        error_ = QString::fromLocal8Bit(text.error().message());
        Q_EMIT errorChanged();
        return;
    }
    if (!stream && !(*text)->is_text()) {
        showBytes();
        return;
    }
    auto* large = new LargeFile(file, std::move(*text), stream, this);
    connect(large, &LargeFile::told, this,
            [this](const QString& message) { setProblem(message, {}); });
    if (!stream) {
        countOpen(stamp_of(file).size);
    }
    if (wanted_place_.first > 1) {
        large->showLineWhenCounted(wanted_place_.first);
    }
    if (prepare) {
        prepare(*large);
    }
    setViewer(large);
}

// ---------------------------------------------------------------- preview

QString Document::previewName() const {
    const auto kind = static_cast<Preview::Kind>(preview_kind_);
    return kind == Preview::Kind::None    ? QString()
           : kind == Preview::Kind::Table ? tr("Table")
                                          : tr("Preview");
}

// After the language, the name or all of the text has changed
void Document::updatePreview() {
    const auto kind = static_cast<std::uint8_t>(
        viewer_ != nullptr || !loaded_ ? Preview::Kind::None : Preview::kindOf(*this));
    if (kind == preview_kind_) {
        return;
    }
    preview_kind_ = kind;
    preview_mode_ = TextOnly;
    Preview* const before = std::exchange(preview_, nullptr);
    Q_EMIT previewChanged();
    if (before != nullptr) {
        before->deleteLater();
    }
}

void Document::setPreviewMode(PreviewMode mode) {
    if (mode == preview_mode_ || preview_kind_ == 0) {
        return;
    }
    if (preview_ == nullptr) {
        preview_ = Preview::make(static_cast<Preview::Kind>(preview_kind_), this);
    }
    if (preview_mode_ == TextOnly && counts_ && !isRemote()) {
        using Names = std::array<std::string_view, 7>;
        constexpr Names events{"",
                               "svg_preview",
                               "table_preview",
                               "markdown_preview",
                               "calendar_preview",
                               "mail_preview",
                               "rtf_preview"};
        count_use(events.at(preview_kind_), {{"beside", mode == Beside}});
    }
    preview_mode_ = mode;
    preview_->setActive(mode != TextOnly);
    Q_EMIT previewChanged();
}

// A file that is no text, by its first bytes
void Document::showBytes() {
    std::array<char, file_kind_bytes> first{};
    std::ifstream in(file_, std::ios::binary);
    in.read(first.data(), first.size());
    const std::string_view begin(first.data(), static_cast<std::size_t>(in.gcount()));
    const auto [viewer, kind, format] = make_viewer(file_, begin, this);
    if (viewer == nullptr) {
        showHex(true);
        return;
    }
    if (std::exchange(counts_, true)) {
        count_use("viewer_open", {{"kind", std::string(kind)}, {"format", std::string(format)}});
    }
    connect(viewer, &Viewer::failed, this, [this, viewer = viewer](const QString& reason) {
        if (viewer == viewer_) {
            switch_name_.clear();
            showHex(true);
            setProblem(reason, {});
        }
    });
    if (const auto place = storage_ != nullptr ? storage_->placeIn(file_) : std::nullopt) {
        viewer->returnTo(*place);
    }
    connect(viewer, &Viewer::bytesWanted, this, [this](quint64 offset, quint64 count) {
        showHex(true);
        if (auto* hex = qobject_cast<HexViewer*>(viewer_)) {
            hex->show(offset, count);
        }
    });
    watchChanges(viewer);
    setViewer(viewer);
}

// Of a viewer that can change its file
void Document::watchChanges(Viewer* viewer) {
    connect(viewer, &Viewer::modifiedChanged, this, [this, viewer] {
        if (const auto stamp = viewer->stamp()) {
            stamp_ = *stamp;
        }
        if (viewer == viewer_) {
            updateModified();
        }
    });
}

bool Document::showsHex() const {
    return qobject_cast<HexViewer*>(viewer_) != nullptr;
}

void Document::showHex(bool shown) {
    if (isRemote()) {
        setProblem(tr("The bytes of a file on a host cannot show."), {});
        return;
    }
    if (!shown) {
        setViewer(nullptr);
        waits_ = true;
        openNow();
        return;
    }
    auto bytes = HexFile::open(file_);
    if (!bytes) {
        setProblem(QString::fromLocal8Bit(bytes.error().message()), {});
        return;
    }
    rememberPlace();
    discardRecovery();
    buffer_ = TextBuffer(); // the text comes from the file when it shows again
    saved_text_ = {};
    recovered_ = false;
    stamp_ = bytes->stamp();
    auto* hex = new HexViewer(file_, std::move(*bytes), this);
    connect(hex, &HexViewer::told, this,
            [this](const QString& message) { setProblem(message, {}); });
    connect(hex, &Viewer::modifiedChanged, this, [this, hex] {
        stamp_ = hex->bytes().stamp();
        updateModified();
    });
    setViewer(hex);
}

void Document::setViewer(Viewer* viewer) {
    Viewer* before = std::exchange(viewer_, viewer);
    if (viewer == nullptr || !showsHex()) {
        switch_name_ = viewer != nullptr ? viewer->switchName() : QString();
    }
    loaded_ = viewer != nullptr;
    updateModified();
    updatePreview();
    setProblem({}, {});
    Q_EMIT viewerChanged();
    Q_EMIT loadedChanged();
    Q_EMIT unusedChanged();
    if (before != nullptr) {
        before->deleteLater(); // it can be the one that asks for this
    }
}

void Document::editLarge() {
    if (log_ != nullptr) {
        setFollows(false);
        return;
    }
    const auto* large = qobject_cast<LargeFile*>(viewer_);
    if (large == nullptr || !large->canEdit()) {
        return;
    }
    const std::shared_ptr<LargeText> text = large->text();
    if (const auto line = text->number_of(text->line_start(large->state.caret))) {
        showPlace(static_cast<std::size_t>(*line) + 1, 1);
    }
    setViewer(nullptr);
    counts_ = false;
    if (!file_.empty()) {
        open(file_);
        return;
    }
    // Output that has ended
    const auto size = static_cast<std::size_t>(text->size());
    const auto content = std::make_shared_for_overwrite<char[]>(size);
    const std::string bytes = text->read(0, size);
    std::ranges::copy(bytes, content.get());
    create(decode_text(std::shared_ptr<char>(content, content.get()), bytes.size()).text);
    findPlace();
}

void Document::show(const LoadedFile& content) {
    trace::mark("file_shown");
    if (recovered_) {
        return; // the unsaved text came back while the file was loading
    }
    if (content && content->binary && !file_.empty()) {
        showBytes();
        if (viewer_ != nullptr) {
            return;
        }
    }
    if (content) {
        format_ = content->format;
        stamp_ = content->stamp;
        buffer_ = TextBuffer(content->text);
    } else if (content.error() != std::errc::no_such_file_or_directory) {
        error_ = QString::fromLocal8Bit(content.error().message());
        Q_EMIT errorChanged();
        return;
    }
    saved_text_ = buffer_.text();
    saved_format_ = format_;
    detectLanguage();
    loaded_ = true;
    updatePreview();
    if (preview_kind_ == static_cast<int>(Preview::Kind::RichText)) {
        setPreviewMode(PreviewOnly); // The code is for few people.
    }
    if (content && !file_.empty()) {
        countOpen(content->stamp.size);
    }
    counts_ = true;
    findPlace();
    Q_EMIT formatChanged();
    Q_EMIT loadedChanged();
    Q_EMIT unusedChanged();
}

// Only a file on this computer, and not again with each launch
void Document::countOpen(std::uintmax_t bytes) {
    if (std::exchange(counts_, true) && !isRemote()) {
        count_use("file_open", {{"language", std::string(language().id)},
                                {"size", std::string(size_class(bytes))}});
    }
}

void Document::findPlace() {
    if (wanted_place_.first != 0) {
        setPlace(wanted_place_.first, wanted_place_.second);
        return;
    }
    const auto place = storage_ != nullptr ? storage_->placeIn(file_) : std::nullopt;
    if (place) {
        const auto in_text = [this](std::uint64_t offset) {
            return std::min<std::size_t>(offset, text().size());
        };
        view = {.selections = {{.anchor = in_text(place->anchor), .caret = in_text(place->caret)}},
                .top = text().line_start(text().line_of(in_text(place->top)))};
    }
}

void Document::setPlace(std::size_t line, std::size_t column) {
    const std::size_t at = text().offset_at(line, column);
    const std::size_t shown = text().line_of(at);
    view = {.selections = {{.anchor = at, .caret = at}},
            .top = text().line_start(shown - std::min(shown, lines_above_place))};
}

void Document::showPlace(std::size_t line, std::size_t column) {
    wanted_place_ = {line, column};
    if (loaded_ && line != 0) {
        setPlace(line, column);
    }
}

void Document::rememberPlace() {
    if (storage_ != nullptr && viewer_ != nullptr && !file_.empty()) {
        if (const auto place = viewer_->placeToKeep()) {
            storage_->rememberPlace(file_, *place);
        }
        return;
    }
    if (storage_ != nullptr && loaded_ && viewer_ == nullptr && !file_.empty() &&
        !view.selections.empty()) {
        const Selection& main = view.selections[std::min(view.primary, view.selections.size() - 1)];
        storage_->rememberPlace(file_,
                                {.anchor = main.anchor, .caret = main.caret, .top = view.top});
    }
}

void Document::recover(const std::string& id, const RecoveryCopy& copy) {
    waits_ = false;
    if (copy.is_bytes) {
        setFile(copy.file);
        stamp_ = copy.stamp;
        recovery_id_ = id;
        recovered_ = true;
        auto content = std::make_shared<const std::string>(copy.text.substr(0, copy.text.size()));
        auto* pdf = new PdfViewer(copy.file, this, std::move(content), copy.stamp);
        watchChanges(pdf);
        setViewer(pdf);
        return;
    }
    setFile(copy.file);
    format_ = copy.format;
    saved_format_ = copy.format;
    stamp_ = copy.stamp;
    buffer_ = TextBuffer(copy.text);
    view.selections = {{.anchor = copy.caret, .caret = copy.caret}};
    recovered_ = true;
    recovery_id_ = id;
    detectLanguage();
    loaded_ = true;
    updatePreview();
    updateModified();
    Q_EMIT formatChanged();
    Q_EMIT loadedChanged();
    Q_EMIT unusedChanged();
}

void Document::setFile(const std::filesystem::path& file) {
    if (file != file_) {
        if (storage_ != nullptr) {
            if (!file_.empty() && !isRemote()) {
                storage_->watch().remove(file_);
            }
            if (!is_remote(file)) {
                setSudo(false);
                storage_->watch().add(file);
            }
        }
        file_ = file;
        Q_EMIT unusedChanged();
        readEditorConfig();
        if (loaded_) {
            detectLanguage();
        }
        Q_EMIT fileChanged();
    }
}

QString Document::name() const {
    return file_.empty() ? (viewer_ != nullptr ? tr("Output") : tr("Untitled"))
                         : QString::fromStdString(file_.filename().string());
}

QString Document::path() const {
    return QString::fromStdString(file_.string());
}

// ---------------------------------------------------------------- edit

void Document::edit(std::span<const Edit> edits, Selections before) {
    const Text old = buffer_.snapshot();
    const Change change = buffer_.edit(edits, std::move(before));
    if (change != Change{}) {
        textChanged(old, change);
    }
}

void Document::undo() {
    const Text old = buffer_.snapshot();
    if (const auto restored = buffer_.undo()) {
        textChanged(old, restored->change);
        Q_EMIT selectionsRestored(restored->selections);
    }
}

void Document::redo() {
    const Text old = buffer_.snapshot();
    if (const auto restored = buffer_.redo()) {
        textChanged(old, restored->change);
        Q_EMIT selectionsRestored(restored->selections);
    }
}

void Document::textChanged(const Text& old, const Change& change) {
    if (!std::exchange(used_, true)) {
        Q_EMIT unusedChanged();
    }
    updateModified();
    // The first indented lines of a new text decide.
    if (!detected_indentation_ && text().line_count() != old.line_count()) {
        detectIndentation();
    }
    setProblem({}, {});
    Q_EMIT edited(old, change);
}

void Document::setFormat(TextFormat format) {
    if (format.line_ending != format_.line_ending) {
        const Text plain = with_plain_line_breaks(text());
        const CommonParts same = common_parts(text(), plain);
        if (same.prefix != text().size() || plain.size() != text().size()) {
            const std::string changed =
                plain.substr(same.prefix, plain.size() - same.prefix - same.suffix);
            const Edit whole{.offset = same.prefix,
                             .removed = text().size() - same.prefix - same.suffix,
                             .inserted = changed};
            buffer_.seal_undo_step();
            edit({&whole, 1}, {});
        }
    }
    if (format != format_) {
        format_ = format;
        updateModified();
        Q_EMIT formatChanged();
    }
}

void Document::updateModified() {
    if (viewer_ != nullptr) {
        if (std::exchange(modified_, viewer_->isModified()) != modified_) {
            Q_EMIT modifiedChanged();
        }
        if (!modified_) {
            discardRecovery();
        } else if (storage_ != nullptr && !recovery_timer_.isActive() && viewer_->keeper()) {
            recovery_timer_.start(viewer_->keptSize() < large_text ? recovery_delay
                                                                   : recovery_delay_large);
        }
        return;
    }
    const bool untouched =
        (text().same_as(saved_text_) && !recovered_ && format_ == saved_format_) ||
        (file_.empty() && text().empty());
    if (modified_ == untouched) {
        modified_ = !untouched;
        Q_EMIT modifiedChanged();
    }
    if (untouched) {
        discardRecovery();
    } else if (storage_ != nullptr && !recovery_timer_.isActive()) {
        recovery_timer_.start(text().size() < large_text ? recovery_delay : recovery_delay_large);
    }
}

// ---------------------------------------------------------------- language

void Document::setLanguage(const Language& language, bool chosen) {
    language_chosen_ = chosen;
    if (&language != language_) {
        language_ = &language;
        updateIndentation();
        updatePreview();
        Q_EMIT languageChanged();
    }
}

void Document::detectLanguage() {
    if (!language_chosen_) {
        const std::size_t end = std::min(text().line_end(0), longest_first_line);
        const Language& found = language_of(file_, text().substr(0, end));
        if (&found != language_) {
            language_ = &found;
            updatePreview();
            Q_EMIT languageChanged();
        }
    }
    detectIndentation();
}

void Document::detectIndentation() {
    detected_indentation_ = detect_indentation(text());
    updateIndentation();
}

void Document::readEditorConfig() {
    if (storage_ == nullptr || isRemote()) {
        return;
    }
    inBackground([file = file_] { return std::pair(file, read_editorconfig(file)); },
                 [this](const std::pair<std::filesystem::path, EditorConfig>& result) {
                     if (result.first == file_) {
                         editor_config_ = result.second;
                         updateIndentation();
                     }
                 });
}

void Document::setIndentation(Indentation chosen) {
    chosen_indentation_ = chosen;
    updateIndentation();
}

void Document::setDefaultIndentation(Indentation indentation) {
    default_indentation_ = indentation;
    updateIndentation();
}

void Document::updateIndentation() {
    const Indentation now =
        chosen_indentation_.or_else([this] { return editor_config_.indentation(); })
            .or_else([this] { return detected_indentation_; })
            .or_else([this] { return language_->indentation; })
            .value_or(default_indentation_);
    if (now != indentation_) {
        indentation_ = now;
        Q_EMIT indentationChanged();
    }
}

QString Document::languageName() const {
    return QString::fromUtf8(language_->name);
}

QString Document::nameOf(Indentation indentation) {
    return (indentation.tabs ? tr("Tabs: %1") : tr("Spaces: %1")).arg(indentation.width);
}

QString Document::nameOf(TextFormat format) {
    switch (format.encoding) {
    case Encoding::Utf8:
        return format.bom ? tr("UTF-8 with BOM") : QStringLiteral("UTF-8");
    case Encoding::Utf16Le:
        return QStringLiteral("UTF-16 LE");
    case Encoding::Utf16Be:
        return QStringLiteral("UTF-16 BE");
    case Encoding::Utf32Le:
        return QStringLiteral("UTF-32 LE");
    case Encoding::Utf32Be:
        return QStringLiteral("UTF-32 BE");
    case Encoding::Windows1252:
        break;
    }
    return QStringLiteral("Windows Latin 1");
}

QString Document::nameOf(LineEnding ending) {
    return ending == LineEnding::Lf     ? QStringLiteral("LF")
           : ending == LineEnding::CrLf ? QStringLiteral("CRLF")
                                        : QStringLiteral("CR");
}

// ---------------------------------------------------------------- save

void Document::save(IfChanged if_changed) {
    tries_sudo_ = tries_sudo_ && if_changed == IfChanged::Overwrite;
    if_changed_ = if_changed;
    write(file_, if_changed == IfChanged::Ask ? std::optional(stamp_) : std::nullopt);
}

void Document::saveAs(const std::filesystem::path& file) {
    // The file dialog has asked about a file that exists.
    write(file, std::nullopt);
}

void Document::write(const std::filesystem::path& file, std::optional<FileStamp> expected) {
    if (viewer_ != nullptr && !viewer_->saver()) {
        return;
    }
    buffer_.seal_undo_step();
    if (++saves_ == 1) {
        Q_EMIT savingChanged();
    }
    if (viewer_ != nullptr) {
        inBackground([file, expected, save = viewer_->saver()] { return save(file, expected); },
                     [this, file, viewer = QPointer(viewer_)](
                         const std::expected<FileStamp, SaveError>& stamp) {
                         if (--saves_ == 0) {
                             Q_EMIT savingChanged();
                         }
                         if (!stamp) {
                             Q_EMIT saveFailed(stamp.error());
                             return;
                         }
                         setFile(file);
                         if (viewer != nullptr) {
                             viewer->saved(file);
                         }
                         stamp_ = *stamp;
                         Q_EMIT saved();
                     });
        return;
    }
    if (is_remote(file)) {
        writeRemote(file, expected);
        return;
    }
    // This text gets saved, also if the user goes on typing.
    inBackground([file, expected, text = text(),
                  format = format_] { return save_file(file, text, format, expected); },
                 [this, file, text = text(),
                  format = format_](const std::expected<FileStamp, SaveError>& stamp) {
                     saveEnded(file, text, format, stamp);
                 });
}

void Document::saveEnded(const std::filesystem::path& file, const Text& text, TextFormat format,
                         const std::expected<FileStamp, SaveError>& stamp) {
    if (--saves_ == 0) {
        Q_EMIT savingChanged();
    }
    if (!stamp) {
        Q_EMIT saveFailed(stamp.error());
        return;
    }
    stamp_ = *stamp;
    saved_text_ = text;
    saved_format_ = format;
    recovered_ = false;
    setFile(file);
    updateModified();
    Q_EMIT saved();
}

void Document::revert() {
    if (viewer_ != nullptr) {
        viewer_->revert();
    } else if (!file_.empty()) {
        reload(false);
    }
}

void Document::checkDisk() {
    if (viewer_ != nullptr && saves_ == 0) {
        viewer_->checkDisk();
        return;
    }
    if (loaded_ && viewer_ == nullptr && !file_.empty() && !modified_ && saves_ == 0) {
        reload(true);
    }
}

void Document::reload(bool only_if_changed) {
    if (isRemote()) {
        reloadRemote(only_if_changed);
        return;
    }
    struct Result {
        LoadedFile content;
        CommonParts same;
        bool changed = true;
    };
    inBackground(
        [file = file_, old = stamp_, text = text(), only_if_changed] {
            const FileStamp now = stamp_of(file);
            // A file that is gone stays open. The next save makes it again.
            if (only_if_changed && (now == old || now == FileStamp{})) {
                return Result{
                    .content = std::unexpected(std::error_code()), .same = {}, .changed = false};
            }
            Result result{.content = load_file(file), .same = {}};
            if (result.content) {
                result.same = common_parts(text, result.content->text);
            }
            return result;
        },
        [this, text = text(), only_if_changed](const Result& result) {
            if (!result.changed || !text.same_as(this->text())) {
                return; // edited since
            }
            if (result.content) {
                replaceBy(*result.content, result.same);
            } else if (!only_if_changed) {
                Q_EMIT saveFailed(
                    {.kind = SaveError::Kind::System, .code = result.content.error()});
            }
        });
}

void Document::replaceBy(const FileContent& content, CommonParts same) {
    buffer_.seal_undo_step();
    const std::string changed =
        content.text.substr(same.prefix, content.text.size() - same.prefix - same.suffix);
    const Edit difference{.offset = same.prefix,
                          .removed = text().size() - same.prefix - same.suffix,
                          .inserted = changed};
    const Text old = buffer_.snapshot();
    const Change change = buffer_.edit({&difference, 1});
    buffer_.seal_undo_step();
    stamp_ = content.stamp;
    format_ = content.format;
    saved_format_ = content.format;
    saved_text_ = buffer_.text();
    recovered_ = false;
    updateModified();
    if (change != Change{}) {
        Q_EMIT edited(old, change);
    }
    Q_EMIT formatChanged();
}

// ---------------------------------------------------------------- recovery

void Document::keepRecovery(const std::function<void(bool kept)>& then) {
    recovery_timer_.stop();
    const auto bytes = modified_ && viewer_ != nullptr && storage_ != nullptr
                           ? viewer_->keeper()
                           : std::function<std::string()>();
    if (modified_ && ((viewer_ != nullptr && !bytes) || sudo_)) {
        // Its changes have no copy, so a quit asks.
        if (then) {
            then(false);
        }
        return;
    }
    if (storage_ == nullptr || !modified_) {
        if (then) {
            then(true);
        }
        return;
    }
    if (recovery_id_.empty()) {
        recovery_id_ = storage_->recovery().new_id();
        Q_EMIT recoveryChanged();
    }
    if (bytes) {
        inBackground(
            [store = storage_->recovery(), id = recovery_id_, file = file_, stamp = stamp_, bytes] {
                return store
                    .write(id, {.file = file,
                                .title = {},
                                .format = {},
                                .stamp = stamp,
                                .text = Text(bytes()),
                                .is_bytes = true})
                    .has_value();
            },
            [then](bool kept) {
                if (then) {
                    then(kept);
                }
            });
        return;
    }
    buffer_.seal_undo_step();
    const Selections& selections = view.selections;
    inBackground(
        [store = storage_->recovery(), id = recovery_id_,
         copy = RecoveryCopy{.file = file_,
                             .title = {},
                             .format = format_,
                             .stamp = stamp_,
                             .caret = selections.empty() ? 0 : selections.front().caret,
                             .text = text()}] { return store.write(id, copy).has_value(); },
        [then](bool kept) {
            // There is no better place for the text, so a failure only matters at a quit.
            if (then) {
                then(kept);
            }
        });
}

void Document::keepForNextLaunch(const std::function<void(bool kept)>& then) {
    keepRecovery([this, then](bool kept) {
        leaves_ = kept;
        then(kept);
    });
}

void Document::discardRecovery() {
    recovery_timer_.stop();
    if (storage_ != nullptr && !recovery_id_.empty()) {
        storage_->run([store = storage_->recovery(), id = recovery_id_] { store.remove(id); });
        recovery_id_.clear();
    }
}

} // namespace ord
