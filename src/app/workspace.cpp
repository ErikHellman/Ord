// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "workspace.h"

#include "core/file_kind.h"
#include "desktop_actions.h"
#include "help.h"
#include "hex_viewer.h"
#include "large_file.h"
#include "page_pictures.h"
#include "pdf_viewer.h"
#include "preview.h"

#include "count_use.h"
#include "editor_view.h"
#include "file_chooser.h"
#include "settings.h"
#include "storage.h"
#include "theme.h"

#include <QCoreApplication>
#include <QDir>
#include <QDrag>
#include <QFileInfo>
#include <QKeyEvent>
#include <QMimeData>
#include <QPainter>
#include <QPixmap>
#include <QQuickWindow>
#include <QWindow>

#include <algorithm>
#include <array>
#include <fstream>
#include <span>

namespace ord {
namespace {

using namespace Qt::StringLiterals;

constexpr double zoom_step = 1.1;

std::filesystem::path to_path(const QString& path) {
    return {QFile::encodeName(path).toStdString()};
}

constexpr std::array edit_menu{CommandId::Cut,       CommandId::Copy,          CommandId::Paste,
                               CommandId::SelectAll, CommandId::ToggleComment, CommandId::Find,
                               CommandId::GoToLine};
constexpr std::array viewer_menu{CommandId::Copy, CommandId::SelectAll, CommandId::Find,
                                 CommandId::GoToLine};
constexpr std::array pdf_menu{CommandId::Copy,      CommandId::SelectAll,     CommandId::Highlight,
                              CommandId::Underline, CommandId::Strikethrough, CommandId::AddNote,
                              CommandId::Find,      CommandId::GoToLine};
constexpr std::array indentation_choices{Indentation{.width = 2},
                                         Indentation{.width = 3},
                                         Indentation{.width = 4},
                                         Indentation{.width = 8},
                                         Indentation{.tabs = true, .width = 2},
                                         Indentation{.tabs = true, .width = 4},
                                         Indentation{.tabs = true, .width = 8}};
constexpr std::array encoding_choices{TextFormat{},
                                      TextFormat{.bom = true},
                                      TextFormat{.encoding = Encoding::Utf16Le, .bom = true},
                                      TextFormat{.encoding = Encoding::Utf16Be, .bom = true},
                                      TextFormat{.encoding = Encoding::Utf32Le, .bom = true},
                                      TextFormat{.encoding = Encoding::Utf32Be, .bom = true},
                                      TextFormat{.encoding = Encoding::Windows1252}};
constexpr std::array line_ending_choices{LineEnding::Lf, LineEnding::CrLf, LineEnding::Cr};

PdfMarks* marksOf(const Document* document) {
    const auto* const pdf =
        document != nullptr ? qobject_cast<PdfViewer*>(document->viewer()) : nullptr;
    return pdf != nullptr ? pdf->marks() : nullptr;
}

std::span<const CommandId> menuOf(const Document& document) {
    return document.viewer() == nullptr    ? std::span<const CommandId>(edit_menu)
           : marksOf(&document) == nullptr ? std::span<const CommandId>(viewer_menu)
                                           : std::span<const CommandId>(pdf_menu);
}

bool isForPdf(CommandId command) {
    return command >= CommandId::AnnotationBar && command <= CommandId::Pen;
}

} // namespace

Workspace::Workspace(Services services, QObject* parent)
    : QAbstractListModel(parent), services_(services) {
    connect(&services_.settings, &Settings::changed, this, &Workspace::updateFolderMarks);
    for (Side* side : {&left_, &right_}) {
        connect(side, &Side::wanted, this, [this] {
            if (picker_ != nullptr) {
                picker_->cancel();
            }
            activateOther();
        });
    }
}

Workspace::~Workspace() {
    for (const Question& question : questions_) {
        if (question.remote != nullptr) { // a thread waits for it
            question.remote->answer(std::nullopt);
        }
    }
}

// ---------------------------------------------------------------- model

int Workspace::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : count();
}

QVariant Workspace::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= count()) {
        return {};
    }
    if (role == DocumentRole) {
        return QVariant::fromValue(documentAt(index.row()));
    }
    if (role == FolderRole) {
        return folderHint(index.row());
    }
    if (role == PreviewRole) {
        return documentAt(index.row()) == preview_;
    }
    if (role == BesideRole) {
        return documentAt(index.row()) == beside_;
    }
    return {};
}

QHash<int, QByteArray> Workspace::roleNames() const {
    return {{DocumentRole, "document"_ba},
            {FolderRole, "folder"_ba},
            {PreviewRole, "preview"_ba},
            {BesideRole, "beside"_ba}};
}

Document* Workspace::document() const {
    return current_ >= 0 ? documentAt(current_) : nullptr;
}

Search* Workspace::search() const {
    return searchOf(document());
}

Search* Workspace::makeSearch() {
    if (search() == nullptr && document() != nullptr) {
        searches_[document()] = std::make_unique<Search>(document());
        updateSides();
        Q_EMIT searchChanged();
    }
    return search();
}

int Workspace::indexOf(const Document* document) const {
    const auto found = std::ranges::find(tabs_, document, &std::unique_ptr<Document>::get);
    return found != tabs_.end() ? static_cast<int>(found - tabs_.begin()) : -1;
}

// The folder, for a tab whose name another tab has too.
QString Workspace::folderHint(int index) const {
    const Document* document = documentAt(index);
    const bool same_name = std::ranges::count_if(tabs_, [&](const auto& tab) {
                               return tab->name() == document->name() && !tab->file().empty();
                           }) > 1;
    QStringList hints;
    if (!document->file().empty() && same_name) {
        hints.append(QString::fromStdString(document->file().parent_path().filename().string()));
    }
    if (document->isRemote()) {
        hints.append(document->host());
    }
    if (document->sudo()) {
        hints.append(u"sudo"_s);
    }
    return hints.join(u" · ");
}

void Workspace::namesChanged() {
    if (count() > 0) {
        Q_EMIT dataChanged(index(0), index(count() - 1), {FolderRole, PreviewRole, BesideRole});
    }
    updateFolderTabs();
    Q_EMIT sessionChanged();
}

// ---------------------------------------------------------------- tabs

namespace {

// A tab under the pointer while the user drags it
QPixmap pictureOf(const Document& document, double ratio) {
    const Theme& theme = *Theme::instance();
    QFont font(theme.font());
    font.setPixelSize(13);
    font.setBold(true);
    constexpr int widest = 240;
    constexpr int margin = 14;
    const QFontMetrics metrics(font);
    const QString name = metrics.elidedText(document.name(), Qt::ElideMiddle, widest);
    const QSize size(metrics.horizontalAdvance(name) + (2 * margin), 2 * margin);
    QPixmap picture(size * ratio);
    picture.setDevicePixelRatio(ratio);
    picture.fill(Qt::transparent);
    QPainter painter(&picture);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(theme.accent());
    painter.setBrush(theme.surface2());
    painter.drawRoundedRect(QRectF({}, size).adjusted(0.5, 0.5, -0.5, -0.5), margin - 0.5,
                            margin - 0.5);
    painter.setPen(theme.accentInk());
    painter.setFont(font);
    painter.drawText(QRect({}, size), Qt::AlignCenter, name);
    return picture;
}

} // namespace

void Workspace::prepare(Document* added) {
    connect(added, &Document::fileChanged, this, &Workspace::namesChanged);
    Settings& settings = services_.settings;
    const auto indentation = [&settings, added] {
        added->setDefaultIndentation(settings.indentation());
    };
    settings.disconnect(added); // from the window that it was in
    connect(&settings, &Settings::changed, added, indentation);
    indentation();
    connect(added, &Document::modifiedChanged, this, [this, added] {
        if (added->modified()) {
            keepTab(added);
        }
        updateFolderTabs();
    });
    connect(added, &Document::saved, this, [this, added] { keepTab(added); });
    connect(added, &Document::remoteChanged, this, &Workspace::namesChanged);
    // Later, because the document goes away
    connect(
        added, &Document::isRemoteFolder, this, [this, added] { openAsFolder(added); },
        Qt::QueuedConnection);
    for (const auto change : {&Document::modifiedChanged, &Document::recoveryChanged,
                              &Document::languageChanged, &Document::viewerChanged}) {
        connect(added, change, this, &Workspace::sessionChanged);
    }
}

void Workspace::insert(std::unique_ptr<Document> document, int place) {
    prepare(document.get());
    beginInsertRows({}, place, place);
    tabs_.insert(tabs_.begin() + place, std::move(document));
    endInsertRows();
    show(place);
}

Document* Workspace::add(std::unique_ptr<Document> document) {
    Document* added = document.get();
    const Document* now = this->document();
    const bool unused = now != nullptr && now->loaded() && now->file().empty() &&
                        now->viewer() == nullptr && now->text().empty() && !now->modified() &&
                        !added->file().empty();
    const int place = current_ + 1;
    insert(std::move(document), place);
    if (unused) {
        remove(place - 1);
    }
    if (added->loaded()) {
        Q_EMIT arrived();
    } else {
        connect(
            added, &Document::loadedChanged, this,
            [this, added] {
                if (added == this->document()) {
                    Q_EMIT arrived();
                }
            },
            Qt::SingleShotConnection);
    }
    Q_EMIT countChanged();
    namesChanged();
    return added;
}

Workspace::Tab Workspace::take(int index) {
    Document* document = documentAt(index);
    if (document == this->document()) {
        activateOther();
    }
    if (document == beside_) {
        endSplit();
    }
    rememberPlace(document); // the view leaves it
    const ViewState view = document->view;
    Tab tab;
    tab.search = nullptr;
    if (const auto search = searches_.find(document); search != searches_.end()) {
        tab.search = std::move(search->second);
        searches_.erase(search);
        updateSides(); // the views leave the search
        Q_EMIT searchChanged();
    }
    tab.document = extract(index);
    tab.document->disconnect(this);
    tab.document->view = view;
    if (tabs_.empty()) {
        may_close_ = true;
        Q_EMIT emptied();
    }
    return tab;
}

void Workspace::add(Tab tab, int before) {
    Document* document = tab.document.get();
    const Document* now = this->document();
    const bool unused = count() == 1 && now->unused();
    if (tab.search != nullptr) {
        searches_[document] = std::move(tab.search);
    }
    insert(std::move(tab.document), before < 0 || before > count() ? count() : before);
    if (unused) {
        remove(indexOf(now));
    }
    Q_EMIT countChanged();
    namesChanged();
}

Document* Workspace::newTab() {
    auto document = std::make_unique<Document>(&services_.storage);
    document->create();
    return add(std::move(document));
}

int Workspace::find(const std::filesystem::path& file) const {
    const auto same = std::ranges::find_if(tabs_, [&](const auto& tab) {
        std::error_code ignored;
        return !tab->file().empty() &&
               (tab->file() == file || (!is_remote(file) && !tab->isRemote() &&
                                        std::filesystem::equivalent(tab->file(), file, ignored)));
    });
    return same != tabs_.end() ? static_cast<int>(same - tabs_.begin()) : -1;
}

Document* Workspace::openFile(const std::filesystem::path& file) {
    std::error_code error;
    std::filesystem::path absolute = std::filesystem::absolute(file, error).lexically_normal();
    if (error || is_remote(file)) {
        absolute = is_remote(file) && services_.storage.hasRemotes()
                       ? services_.storage.remotes().resolve(file)
                       : file;
    }
    if (const int open = find(absolute); open >= 0) {
        keepTab(documentAt(open));
        select(open);
        return documentAt(open);
    }
    auto document = std::make_unique<Document>(&services_.storage);
    services_.settings.addRecentFile(QString::fromStdString(absolute.string()));
    Document* added = document.get();
    if (is_large_file(absolute)) {
        document->expect(absolute);
        add(std::move(document));
        openLarge(added, absolute);
        return added;
    }
    document->open(absolute);
    return add(std::move(document));
}

void Workspace::openLarge(Document* document, const std::filesystem::path& file) {
    std::error_code error;
    const std::uint64_t size = std::filesystem::file_size(file, error);
    const auto text = LargeText::open(file);
    if (size > largest_file_to_edit() || (text && !(*text)->is_text())) { // or hex
        document->openReadOnly(file);
        return;
    }
    ask({.title = tr("“%1” is large").arg(document->name()),
         .text = tr("It has %1. To edit it, Ord reads all of it into the memory. Read-only opens "
                    "at once, also follows a log that grows, and can go to the editor later.")
                     .arg(LargeFile::nameOf(size)),
         .buttons = {tr("Open Read-Only"), tr("Edit"), tr("Cancel")},
         .then = [this, file, document = QPointer(document)](int button, const QString&) {
             if (document == nullptr) {
                 return;
             }
             if (button == 0) {
                 document->openReadOnly(file);
             } else if (button == 1) {
                 document->open(file);
             } else {
                 close(indexOf(document));
             }
         }});
}

Document* Workspace::follow(const std::filesystem::path& stream) {
    auto document = std::make_unique<Document>(&services_.storage);
    document->follow(stream);
    const Document* now = this->document();
    const int unused = now != nullptr && now->unused() ? current_ : -1;
    Document* added = add(std::move(document));
    if (unused >= 0) {
        remove(unused);
    }
    return added;
}

void Workspace::open(const std::vector<Target>& targets,
                     const std::shared_ptr<const void>& until_closed) {
    Document* first = nullptr;
    for (const Target& target : targets) {
        std::error_code error;
        if (!is_remote(target.file) && std::filesystem::is_directory(target.file, error)) {
            if (folder_ == nullptr || folder_->root() != target.file) {
                Q_EMIT folderWanted(target.file);
            }
            continue;
        }
        Document* document = openFile(target.file);
        if (target.line != 0 && document == this->document() && document->loaded() &&
            editor() != nullptr) {
            editor()->goTo(target.line, std::max<std::size_t>(target.column, 1));
        } else {
            document->showPlace(target.line, target.column);
        }
        if (until_closed != nullptr) {
            document->keep(until_closed);
        }
        first = first == nullptr ? document : first;
    }
    if (first != nullptr) {
        select(indexOf(first));
    }
}

void Workspace::rememberPlace(Document* document) {
    for (const Side* side : {&left_, &right_}) {
        if (document == side->document() && document->loaded() && side->editor() != nullptr) {
            document->view = side->editor()->viewState();
        }
    }
    document->rememberPlace();
}

void Workspace::rememberPlaces() {
    for (const auto& tab : tabs_) {
        rememberPlace(tab.get());
    }
}

void Workspace::show(int index) {
    current_ = index;
    Document* shown = document();
    std::erase_if(history_, [shown](const QPointer<Document>& entry) {
        return entry == nullptr || entry == shown;
    });
    history_.emplace_back(shown);
    if (git_ != nullptr) {
        git_->disconnect(this);
    }
    git_ = gitOf(shown);
    connect(git_, &GitFile::repositoryChanged, this, &Workspace::findRepository);
    findRepository();
    updateSides();
    Q_EMIT currentChanged();
    Q_EMIT searchChanged();
    updateFolderTabs();
}

void Workspace::select(int index) {
    if (index >= 0 && index < count() && index != current_) {
        if (picker_ != nullptr) {
            picker_->cancel(); // it is for the text that shows now
        }
        if (documentAt(index) == beside_) {
            activateOther();
        } else {
            show(index);
        }
    }
}

// Does not stop at the tab beside this one.
void Workspace::stepTab(int by) {
    const int all = count();
    for (int step = 1; step < all; ++step) {
        const int index = ((current_ + (by * step)) % all + all) % all;
        if (documentAt(index) != beside_) {
            select(index);
            return;
        }
    }
}

void Workspace::move(int from, int to) {
    if (from == to || from < 0 || to < 0 || from >= count() || to >= count()) {
        return;
    }
    const Document* shown = document();
    beginMoveRows({}, from, from, {}, to > from ? to + 1 : to);
    const auto first = tabs_.begin() + std::min(from, to);
    const auto last = tabs_.begin() + std::max(from, to) + 1;
    std::rotate(first, from < to ? first + 1 : last - 1, last);
    endMoveRows();
    if (const int index = indexOf(shown); index != current_) {
        show(index);
    }
}

// Takes a tab out of the window, without a question.
std::unique_ptr<Document> Workspace::extract(int index) {
    Document* now = document();
    beginRemoveRows({}, index, index);
    std::unique_ptr<Document> removed = std::move(tabs_[static_cast<std::size_t>(index)]);
    tabs_.erase(tabs_.begin() + index);
    endRemoveRows();
    if (removed.get() == beside_) {
        beside_ = nullptr;
    }
    if (removed.get() == now) {
        // The next tab, or the one before. The tab beside it has a place already.
        now = nullptr;
        for (int step = 0; step < 2 * count() && now == nullptr; ++step) {
            const int near = step < count() - index ? index + step : count() - 1 - step;
            if (near >= 0 && near < count() && documentAt(near) != beside_) {
                now = documentAt(near);
            }
        }
        if (now == nullptr && beside_ != nullptr) { // it gets the whole window
            now = std::exchange(beside_, nullptr);
        }
    }
    // The views leave the document before it goes.
    if (now == nullptr) {
        current_ = -1;
        git_ = nullptr;
        findRepository();
        updateSides();
        Q_EMIT currentChanged();
        Q_EMIT searchChanged();
    } else {
        show(indexOf(now));
    }
    Q_EMIT countChanged();
    namesChanged();
    return removed;
}

void Workspace::remove(int index) {
    rememberPlace(documentAt(index));
    documentAt(index)->discardRecovery();
    // The views leave the search with the signals in extract().
    const auto search = searches_.extract(documentAt(index));
    const std::unique_ptr<Document> removed = extract(index);
}

void Workspace::checkDisk() const {
    for (const auto& tab : tabs_) {
        tab->checkDisk();
    }
    if (folder_ != nullptr) {
        folder_->refreshIfConnected();
    }
}

// ---------------------------------------------------------------- drag and drop

namespace {

constexpr auto tab_format = "application/x-ord-tab"_L1;

struct Dragged {
    QPointer<Workspace> from;
    QPointer<Document> document;
    bool dropped = false;
};
Dragged dragged; // there is only one pointer

} // namespace

void Workspace::openUrls(const QList<QUrl>& urls) {
    std::vector<Target> targets;
    for (const QUrl& url : urls) {
        if (url.isLocalFile()) {
            targets.push_back({.file = to_path(url.toLocalFile())});
        }
    }
    open(targets);
}

bool Workspace::isTab(const QStringList& formats) {
    return formats.contains(tab_format) && dragged.document != nullptr;
}

void Workspace::dragTab(int index, QQuickItem* strip) {
    if (index < 0 || index >= count() || dragged.document != nullptr) {
        return;
    }
    dragged = {.from = this, .document = documentAt(index)};
    auto* drag = new QDrag(strip);
    auto* data = new QMimeData;
    data->setData(tab_format, QByteArray::number(QCoreApplication::applicationPid()));
    drag->setMimeData(data);
    drag->setPixmap(pictureOf(*dragged.document, strip->window()->effectiveDevicePixelRatio()));
    drag->setHotSpot({20, 14});
    const QPointer<Workspace> self = this;
    drag->exec(Qt::MoveAction);
    // Dropped on nothing: it gets a window of its own.
    const Dragged done = std::exchange(dragged, {});
    if (self != nullptr && !done.dropped && done.document != nullptr) {
        if (const int now = indexOf(done.document); now >= 0) {
            Q_EMIT moveToNewWindow(now);
        }
    }
}

void Workspace::dropTab(int before) {
    takeDragged(before);
    dropped_ = nullptr;
}

bool Workspace::takeDragged(int before) {
    if (dragged.document == nullptr || dragged.from == nullptr) {
        return false;
    }
    dragged.dropped = true;
    dropped_ = dragged.document;
    const int from = dragged.from->indexOf(dragged.document);
    if (from < 0) {
        return false;
    }
    if (dragged.from == this) {
        if (before >= 0) {
            move(from, before > from ? before - 1 : before);
        }
        return true;
    }
    add(dragged.from->take(from), before);
    if (window_ != nullptr) {
        window_->requestActivate();
    }
    return true;
}

// ---------------------------------------------------------------- close

void Workspace::close(int index) {
    if (index >= 0 && index < count()) {
        closeAll({documentAt(index)}, false);
    }
}

bool Workspace::requestClose() {
    if (may_close_) {
        return true;
    }
    std::vector<Document*> all;
    all.reserve(tabs_.size());
    for (const auto& tab : tabs_) {
        all.push_back(tab.get());
    }
    closeAll(all, true);
    return may_close_;
}

void Workspace::closeAll(const std::vector<Document*>& documents, bool window) {
    if (closing_ && !questions_.empty()) {
        return; // the question about it still shows
    }
    closing_ = Closing{.all = {documents.begin(), documents.end()}, .window = window};
    continueClosing();
}

void Workspace::cancelClosing() {
    closing_.reset();
    Q_EMIT closeCancelled();
}

// Asks about one document after another. Closes nothing until all have an answer, so that
// Cancel leaves the window as it was.
void Workspace::continueClosing() {
    while (closing_ && closing_->next < closing_->all.size()) {
        Document* document = closing_->all[closing_->next];
        if (document == nullptr || document->leaves() ||
            (!document->modified() && !document->saving())) {
            ++closing_->next;
            continue;
        }
        const auto saved = [this](bool done) {
            if (done) {
                continueClosing();
            } else {
                cancelClosing();
            }
        };
        if (document->saving()) {
            write(document, saved, [] {});
            return;
        }
        select(indexOf(document));
        ask({.title = tr("Save the changes to “%1”?").arg(document->name()),
             .text = tr("If you don’t save, the changes are lost."),
             .buttons = {tr("Save"), tr("Don’t Save"), tr("Cancel")},
             .then = [this, saved, document = QPointer<Document>(document)](int button,
                                                                            const QString&) {
                 if (!closing_ || document == nullptr) {
                     return;
                 }
                 if (button == 0) {
                     saveDocument(document, saved);
                 } else if (button == 1) {
                     ++closing_->next;
                     continueClosing();
                 } else {
                     cancelClosing();
                 }
             }});
        return;
    }
    if (!closing_) {
        return;
    }
    const Closing done = std::move(*closing_);
    closing_.reset();
    if (done.window || done.all.size() == tabs_.size()) { // the last tab closes its window
        rememberPlaces();
        for (const auto& tab : tabs_) {
            if (!tab->leaves()) {
                tab->discardRecovery();
            }
        }
        may_close_ = true;
        Q_EMIT closeWindow();
        return;
    }
    for (const auto& document : done.all) {
        if (const int index = indexOf(document); index >= 0) {
            remove(index);
        }
    }
}

// ---------------------------------------------------------------- questions

void Workspace::ask(Question question) {
    questions_.push_back(std::move(question));
    if (questions_.size() == 1) {
        Q_EMIT questionChanged();
    }
}

QVariantMap Workspace::question() const {
    if (questions_.empty()) {
        return {};
    }
    const Question& question = questions_.front();
    return {{u"title"_s, question.title},       {u"text"_s, question.text},
            {u"buttons"_s, question.buttons},   {u"input"_s, question.input},
            {u"value"_s, question.value},       {u"symbol"_s, question.symbol},
            {u"box"_s, question.box},           {u"secret"_s, question.secret},
            {u"remember"_s, question.remember}, {u"careful"_s, question.careful}};
}

void Workspace::answer(int button, const QString& input, bool remember) {
    if (questions_.empty() || button < 0) {
        return;
    }
    remember_ = remember;
    const Answered then = std::move(questions_.front().then);
    questions_.pop_front();
    Q_EMIT questionChanged();
    if (then) {
        then(button, input);
    }
}

void Workspace::showProgress(const QString& title, const QString& text,
                             const std::function<void()>& cancel) {
    shows_progress_ = true;
    questions_.push_front({.title = title,
                           .text = text,
                           .buttons = {tr("Cancel")},
                           .then = [this, cancel](int, const QString&) {
                               shows_progress_ = false;
                               cancel();
                           }});
    Q_EMIT questionChanged();
}

void Workspace::endProgress() {
    if (std::exchange(shows_progress_, false)) {
        questions_.pop_front();
        Q_EMIT questionChanged();
    }
}

// ---------------------------------------------------------------- session

Session::Window Workspace::sessionWindow() const {
    Session::Window window;
    window.folder = folder_ != nullptr ? folder_->root() : std::filesystem::path();
    window.beside_is_left = beside_left_;
    window.split = split_part_;
    for (const auto& tab : tabs_) {
        const std::string copy = tab->modified() ? tab->recoveryId() : std::string();
        if (tab->isPassing() || (tab->file().empty() && copy.empty())) {
            continue;
        }
        if (tab.get() == document()) {
            window.current = window.tabs.size();
        } else if (tab.get() == beside_) {
            window.beside = window.tabs.size();
        }
        window.tabs.push_back(
            {.file = tab->file(),
             .copy = copy,
             .language = tab->languageChosen() ? std::string(tab->language().id) : std::string(),
             .read_only = qobject_cast<LargeFile*>(tab->viewer()) != nullptr});
    }
    if (window.beside == window.current) { // the tab in front is not a part of the session
        window.beside.reset();
    }
    return window;
}

void Workspace::restore(const Session::Window& window, std::unique_ptr<Document> front) {
    beginResetModel();
    int current = -1;
    QPointer<Document> beside;
    for (std::size_t i = 0; i < window.tabs.size(); ++i) {
        const Session::Tab& tab = window.tabs[i];
        const bool same = front != nullptr && !tab.file.empty() && tab.file == front->file();
        std::unique_ptr<Document> document =
            same ? std::exchange(front, nullptr) : std::make_unique<Document>(&services_.storage);
        if (const Language* language = language_by_id(tab.language)) {
            document->setLanguage(*language);
        }
        if (same) {
            current = static_cast<int>(tabs_.size());
        } else if (!tab.file.empty()) {
            document->openLater(tab.file, tab.read_only);
        }
        if (!tab.copy.empty()) {
            restored_[tab.copy] = document.get();
        }
        if (window.beside == i) {
            beside = document.get();
        }
        prepare(document.get());
        tabs_.push_back(std::move(document));
    }
    const int last = static_cast<int>(window.current);
    if (front != nullptr) {
        prepare(front.get());
        current = window.tabs.empty() ? 0 : last + 1;
        tabs_.insert(tabs_.begin() + current, std::move(front));
    } else if (tabs_.empty()) {
        auto document = std::make_unique<Document>(&services_.storage);
        document->create();
        prepare(document.get());
        tabs_.push_back(std::move(document));
        current = 0;
    } else if (current < 0) {
        current = last;
    }
    endResetModel();
    if (beside != documentAt(current)) {
        beside_ = std::move(beside);
        beside_left_ = window.beside_is_left;
    }
    split_part_ = std::clamp(window.split, 0.05, 0.95);
    show(current);
    Q_EMIT countChanged();
    namesChanged();
}

bool Workspace::recoverTab(const std::string& copy, const std::string& own_id,
                           const RecoveryCopy& text) {
    const auto entry = restored_.extract(copy);
    if (entry.empty() || entry.mapped() == nullptr || entry.mapped()->modified()) {
        return false;
    }
    entry.mapped()->recover(own_id, text);
    return true;
}

void Workspace::endRestore() {
    for (const auto& [copy, document] : std::exchange(restored_, {})) {
        if (document != nullptr && document->file().empty() && !document->loaded()) {
            if (count() == 1) {
                document->create();
            } else {
                remove(indexOf(document));
            }
        }
    }
}

// ---------------------------------------------------------------- open and save

QString Workspace::folderOf(const Document* document) const {
    // The dialogs of the desktop only know this computer.
    if (document != nullptr && !document->file().empty() && !document->isRemote()) {
        return QString::fromStdString(document->file().parent_path().string());
    }
    const QStringList recent = services_.settings.recentFiles();
    const auto here =
        std::ranges::find_if(recent, [](const QString& path) { return !is_remote(to_path(path)); });
    return here == recent.end() ? QDir::homePath() : QFileInfo(*here).path();
}

void Workspace::openWithDialog() {
    const QString folder = folderOf(document());
    services_.chooser.open(
        window_, folder,
        [self = QPointer(this), folder](FileChooser::Answer answer, const QStringList& paths) {
            if (self == nullptr) {
                return;
            }
            for (const QString& path : paths) {
                self->openFile(to_path(path));
            }
            if (answer == FileChooser::Answer::NoDialog) {
                self->ask({.title = tr("Open a file"),
                           .text = tr("This desktop has no file dialog for Ord."),
                           .buttons = {tr("Open"), tr("Cancel")},
                           .input = true,
                           .value = folder + u'/',
                           .then = [self](int button, const QString& input) {
                               if (button == 0 && !input.isEmpty()) {
                                   self->openFile(to_path(input));
                               }
                           }});
            }
        });
}

void Workspace::saveDocument(Document* document, const Saved& then) {
    if (document->file().empty()) {
        saveAs(document, then);
    } else {
        write(document, then, [document] { document->save(); });
    }
}

void Workspace::saveAs(Document* document, const Saved& then) {
    const QString folder = folderOf(document);
    const QString name = document->file().empty() ? tr("Untitled.txt") : document->name();
    const auto save_to = [self = QPointer(this), document = QPointer(document),
                          then](const QString& path) {
        if (self != nullptr && document != nullptr) {
            self->write(document, then, [document, path] { document->saveAs(to_path(path)); });
            self->services_.settings.addRecentFile(path);
        }
    };
    services_.chooser.save(
        window_, folder, name,
        [self = QPointer(this), then, save_to, folder, name](FileChooser::Answer answer,
                                                             const QStringList& paths) {
            if (self == nullptr) {
                return;
            }
            if (answer == FileChooser::Answer::Chosen) {
                save_to(paths.first());
            } else if (answer == FileChooser::Answer::Cancelled) {
                then(false);
            } else {
                self->ask({.title = tr("Save as"),
                           .text = tr("This desktop has no file dialog for Ord. A file with this "
                                      "name is replaced."),
                           .buttons = {tr("Save"), tr("Cancel")},
                           .input = true,
                           .value = folder + u'/' + name,
                           .then = [then, save_to](int button, const QString& input) {
                               if (button == 0 && !input.isEmpty()) {
                                   save_to(input);
                               } else {
                                   then(false);
                               }
                           }});
            }
        });
}

void Workspace::annotateCopy() {
    const Document* const document = this->document();
    if (marksOf(document) == nullptr) {
        return;
    }
    const std::filesystem::path from = document->file();
    const QString name = tr("%1 (copy).pdf").arg(QString::fromStdString(from.stem().string()));
    const auto save_to = [self = QPointer(this), from](const QString& path) {
        const auto bytes = load_bytes(from);
        const auto copy = bytes ? PdfAnnotations::unsigned_copy(std::make_shared<const std::string>(
                                      bytes->substr(0, bytes->size())))
                                : std::nullopt;
        const std::filesystem::path to = to_path(path);
        const bool done =
            copy && to != from &&
            save_content(to, [&](const PutBytes& put) -> std::expected<void, SaveError> {
                put(*copy);
                return {};
            });
        if (self == nullptr) {
            return;
        }
        if (!done) {
            self->tell(tr("The copy could not be made"),
                       tr("Choose another name or another folder."));
            return;
        }
        self->openFile(to);
        if (PdfMarks* const marks = marksOf(self->document())) {
            marks->setOpen(true);
        }
    };
    services_.chooser.save(
        window_, folderOf(document), name,
        [self = QPointer(this), save_to, folder = folderOf(document),
         name](FileChooser::Answer answer, const QStringList& paths) {
            if (self == nullptr || answer == FileChooser::Answer::Cancelled) {
                return;
            }
            if (answer == FileChooser::Answer::Chosen) {
                save_to(paths.first());
                return;
            }
            self->ask({.title = tr("Annotate a copy"),
                       .text = tr("This desktop has no file dialog for Ord. A file with this name "
                                  "is replaced."),
                       .buttons = {tr("Save"), tr("Cancel")},
                       .input = true,
                       .value = folder + u'/' + name,
                       .then = [save_to](int button, const QString& input) {
                           if (button == 0 && !input.isEmpty()) {
                               save_to(input);
                           }
                       }});
        });
}

// Calls `then` after the save that `start` begins, or that runs already.
void Workspace::write(Document* document, const Saved& then, const std::function<void()>& start) {
    auto* once = new QObject(document);
    connect(document, &Document::saved, once, [document, once, then] {
        document->disconnect(once);
        once->deleteLater();
        then(true);
    });
    connect(document, &Document::saveFailed, once,
            [this, once, document, then](const SaveError& error) {
                document->disconnect(once);
                once->deleteLater();
                explain(document, error, then);
            });
    start();
}

void Workspace::explain(Document* document, const SaveError& error, const Saved& then) {
    const auto overwrite = [this, document = QPointer(document), then] {
        if (document != nullptr) {
            write(document, then, [document] { document->save(Document::IfChanged::Overwrite); });
        }
    };
    switch (error.kind) {
    case SaveError::Kind::ChangedOnDisk:
        ask({.title = tr("Another program changed “%1”").arg(document->name()),
             .text = tr("If you save, the changes of the other program are lost."),
             .buttons = {tr("Save Anyway"), tr("Cancel")},
             .then = [then, overwrite](int button, const QString&) {
                 if (button == 0) {
                     overwrite();
                 } else {
                     then(false);
                 }
             }});
        return;
    case SaveError::Kind::Unencodable: {
        const std::size_t line =
            document->text().line_of(std::min(error.offset, document->text().size()));
        ask({.title = tr("“%1” needs another encoding").arg(document->name()),
             .text = tr("The encoding of this file has no code for a character in line %1.")
                         .arg(line + 1),
             .buttons = {tr("Save as UTF-8"), tr("Cancel")},
             .then = [this, then, document = QPointer(document)](int button, const QString&) {
                 if (button != 0 || document == nullptr) {
                     then(false);
                     return;
                 }
                 TextFormat format = document->format();
                 format.encoding = Encoding::Utf8;
                 document->setFormat(format);
                 saveDocument(document, then);
             }});
        return;
    }
    case SaveError::Kind::Remote: {
        const RemoteError& reason = *document->remoteError();
        const QString text = Remotes::explain(reason, document->host());
        if (reason.kind == RemoteError::Kind::Cancelled) {
            then(false);
        } else if (reason.kind == RemoteError::Kind::NoPermission && !document->sudo()) {
            ask({.title = tr("Save “%1” with sudo?").arg(document->name()),
                 .text =
                     tr("You have no permission to change this file on %1.").arg(document->host()),
                 .buttons = {tr("Save with sudo"), tr("Cancel")},
                 .then = [this, then, document = QPointer(document)](int button, const QString&) {
                     if (button == 0 && document != nullptr) {
                         write(document, then, [document] { document->saveWithSudo(); });
                     } else {
                         then(false);
                     }
                 }});
        } else {
            tell(tr("“%1” could not be saved").arg(document->name()), text);
            then(false);
        }
        return;
    }
    case SaveError::Kind::NotRight:
        ask({.title = tr("“%1” could not be saved").arg(document->name()),
             .text =
                 tr("Ord checked the new file, and it was not right. Your file did not change."),
             .buttons = {tr("OK")},
             .then = {}});
        then(false);
        return;
    case SaveError::Kind::System:
        break;
    }
    ask({.title = tr("“%1” could not be saved").arg(document->name()),
         .text = QString::fromLocal8Bit(error.code.message()),
         .buttons = {tr("OK")},
         .then = {}});
    then(false);
}

// ---------------------------------------------------------------- preview and hex

void Workspace::showPreview(Document::PreviewMode mode) {
    Document* document = this->document();
    if (document == nullptr || document->viewer() != nullptr || mode == document->previewMode()) {
        return;
    }
    const Document::PreviewMode before = document->previewMode();
    const Preview* const left = document->preview();
    const double line = before == Document::PreviewOnly && left != nullptr ? left->topLine()
                        : editor() != nullptr                              ? editor()->topLine()
                                                                           : 0;
    document->setPreviewMode(mode);
    if (Preview* now = document->preview(); now != nullptr && before == Document::TextOnly) {
        now->showLine(line);
    }
    if (before == Document::PreviewOnly && editor() != nullptr && left->syncs()) {
        editor()->showLine(line);
    }
    Q_EMIT editorWanted();
}

void Workspace::followLink(const QString& target) {
    const Document* document = this->document();
    if (document == nullptr || followRemoteLink(*document, target)) {
        return;
    }
    const QUrl link(target);
    const QString scheme = link.scheme().toLower();
    if (scheme == "http"_L1 || scheme == "https"_L1) {
        open_elsewhere(link);
        return;
    }
    static constexpr std::array never{"javascript"_L1, "data"_L1, "vbscript"_L1, "blob"_L1};
    if (std::ranges::contains(never, scheme)) {
        return;
    }
    const auto ask_first = [this](const QString& title, const QString& text, const QUrl& url) {
        ask({.title = title,
             .text = text,
             .buttons = {tr("Open"), tr("Cancel")},
             .then = [url](int button, const QString&) {
                 if (button == 0) {
                     open_elsewhere(url);
                 }
             }});
    };
    const QUrl url = PagePictures::resolve(target, document->file().parent_path());
    if (!url.isLocalFile()) {
        if (!scheme.isEmpty()) {
            ask_first(tr("Open this link in another program?"), target.left(300), link);
        }
        return;
    }
    const std::filesystem::path file = url.toLocalFile().toStdString();
    std::error_code error;
    const auto status = std::filesystem::status(file, error);
    if (!std::filesystem::exists(status)) {
        ask({.title = tr("There is no such file"),
             .text = QString::fromStdString(file.string()),
             .buttons = {tr("OK")},
             .then = {}});
        return;
    }
    const auto begin = [&file] { // only of a real file, because a pipe can wait for ever
        std::string bytes(file_kind_bytes, '\0');
        std::ifstream in(file, std::ios::binary);
        in.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        bytes.resize(static_cast<std::size_t>(in.gcount()));
        return bytes;
    };
    if (std::filesystem::is_regular_file(status)) {
        const std::string first = begin();
        if (!first.contains('\0') || !picture_format(first).empty() || is_pdf(first)) {
            open({Target{.file = file}});
            return;
        }
    }
    ask_first(std::filesystem::is_directory(status) ? tr("Open this folder in the file manager?")
                                                    : tr("Open this file in another program?"),
              QString::fromStdString(file.string()), url);
}

void Workspace::openInOtherApp() {
    if (const Document* document = this->document(); document != nullptr && !document->isRemote()) {
        open_elsewhere(QUrl::fromLocalFile(QString::fromStdString(document->file().string())));
    }
}

void Workspace::toggleHex() {
    Document* document = this->document();
    if (document == nullptr || !document->loaded() || document->file().empty() ||
        document->isRemote()) {
        return;
    }
    const auto toggle = [document = QPointer(document)] {
        if (document != nullptr) {
            document->showHex(!document->showsHex());
        }
    };
    if (!document->modified()) {
        toggle();
        return;
    }
    ask({.title = tr("Save “%1” first?").arg(document->name()),
         .text = tr("The other view reads the file again, so your changes must be in the file."),
         .buttons = {tr("Save"), tr("Cancel")},
         .then = [this, document = QPointer(document), toggle](int button, const QString&) {
             if (button == 0 && document != nullptr) {
                 saveDocument(document, [toggle](bool saved) {
                     if (saved) {
                         toggle();
                     }
                 });
             }
         }});
}

void Workspace::toggleHexEditing() {
    Document* document = this->document();
    auto* hex = document != nullptr ? qobject_cast<HexViewer*>(document->viewer()) : nullptr;
    if (hex == nullptr) {
        return;
    }
    if (hex->isEditing()) {
        hex->setEditing(false);
        return;
    }
    ask({.title = tr("Change the bytes of “%1”?").arg(document->name()),
         .text = tr("One wrong byte can make a file useless for other programs. What you type "
                    "replaces bytes, so the file keeps its length. Only a save changes the file."),
         .buttons = {tr("Enable Editing"), tr("Cancel")},
         .then = [hex = QPointer(hex)](int button, const QString&) {
             if (button == 0 && hex != nullptr) {
                 hex->setEditing(true);
             }
         }});
}

// ---------------------------------------------------------------- menus

QVariantList Workspace::choices(const QString& menu) const {
    QVariantList all;
    const Document* document = this->document();
    if (document == nullptr) {
        return all;
    }
    if (menu.startsWith("preview-"_L1)) {
        return document->preview() != nullptr ? document->preview()->choices(menu) : all;
    }
    const auto add = [&all](const QString& label, bool checked) {
        all.push_back(QVariantMap{{u"label"_s, label}, {u"checked"_s, checked}});
    };
    if (menu == "row"_L1) {
        return rowChoices();
    }
    if (menu == "tab"_L1) {
        return tabChoices();
    }
    if (menu == "tabs"_L1) {
        for (int i = 0; i < count(); ++i) {
            const QString folder = folderHint(i);
            add(folder.isEmpty() ? documentAt(i)->name()
                                 : documentAt(i)->name() + u" · "_s + folder,
                i == current_);
        }
    } else if (menu == "edit"_L1) {
        for (const CommandId id : menuOf(*document)) {
            const auto command = std::ranges::find(commands(), id, &Command::id);
            const QList<int> key = services_.settings.keymap().keys(*command);
            const QString keys = key.empty() ? QString() : key_caps(key.front()).join(u'+');
            all.push_back(
                QVariantMap{{u"label"_s, QCoreApplication::translate("Command", command->title)},
                            {u"checked"_s, false},
                            {u"keys"_s, keys}});
        }
    } else if (menu == "indentation"_L1) {
        for (const Indentation indentation : indentation_choices) {
            add(Document::nameOf(indentation), indentation == document->indentation());
        }
    } else if (menu == "encoding"_L1) {
        for (const TextFormat format : encoding_choices) {
            add(Document::nameOf(format), Document::nameOf(format) == document->encodingName());
        }
    } else {
        for (const LineEnding ending : line_ending_choices) {
            const QString system = ending == LineEnding::Lf     ? tr("Linux, macOS")
                                   : ending == LineEnding::CrLf ? tr("Windows")
                                                                : tr("old Mac");
            add(tr("%1 (%2)").arg(Document::nameOf(ending), system),
                ending == document->format().line_ending);
        }
    }
    return all;
}

void Workspace::choose(const QString& menu, int index) {
    Document* document = this->document();
    const auto chosen = static_cast<std::size_t>(index);
    if (document == nullptr || index < 0) {
        return;
    }
    TextFormat format = document->format();
    if (menu.startsWith("preview-"_L1)) {
        if (document->preview() != nullptr) {
            document->preview()->choose(menu, index);
        }
    } else if (menu == "row"_L1) {
        chooseForRow(index);
    } else if (menu == "tab"_L1) {
        chooseForTab(index);
    } else if (menu == "tabs"_L1) {
        select(index);
    } else if (menu == "edit"_L1) {
        const std::span<const CommandId> all = menuOf(*document);
        if (chosen < all.size()) {
            run(all[chosen]);
        }
    } else if (menu == "indentation"_L1 && chosen < indentation_choices.size()) {
        document->setIndentation(indentation_choices.at(chosen));
    } else if (menu == "encoding"_L1 && chosen < encoding_choices.size()) {
        format.encoding = encoding_choices.at(chosen).encoding;
        format.bom = encoding_choices.at(chosen).bom;
        document->setFormat(format);
    } else if (menu == "line-ending"_L1 && chosen < line_ending_choices.size()) {
        format.line_ending = line_ending_choices.at(chosen);
        document->setFormat(format);
    }
}

// ---------------------------------------------------------------- picker

void Workspace::openPicker(Picker::Mode mode) {
    if (picker_ != nullptr) {
        const bool same = picker_->mode() == mode;
        picker_->cancel();
        if (same) { // the key of the picker closes it
            return;
        }
    }
    QString hint;
    std::vector<Picker::Entry> entries;
    switch (mode) {
    case Picker::Mode::Everything:
        hint = tr("Find commands, tabs and recent files, or :line");
        entries = everything();
        break;
    case Picker::Mode::Languages:
        hint = tr("Find a language by its name or file extension");
        entries = languageEntries();
        break;
    case Picker::Mode::Shortcuts:
        hint = tr("Find a keyboard shortcut");
        entries = shortcutEntries();
        break;
    case Picker::Mode::Remote:
        hint = tr("Select a host, or type host:/path");
        entries = remoteEntries();
        break;
    }
    picker_.reset(new Picker(mode, hint, std::move(entries)));
    if (mode == Picker::Mode::Everything && editor() != nullptr) {
        picker_->left = [this](const QString& text) {
            if (text.startsWith(u'?') && text.size() > 3) {
                countHelpSearch(text.sliced(1), nullptr, 0);
            }
        };
    }
    if (mode == Picker::Mode::Remote) {
        prepareRemotePicker();
    }
    Document* document = this->document();
    if (mode == Picker::Mode::Languages && document != nullptr) {
        picker_->restore = [document = QPointer(document), language = &document->language(),
                            chosen = document->languageChosen()] {
            if (document != nullptr) {
                document->setLanguage(*language, chosen);
            }
        };
    } else if (mode == Picker::Mode::Everything && editor() != nullptr) {
        const Document* now = this->document();
        Viewer* const shows = now != nullptr ? now->viewer() : nullptr;
        picker_->restore =
            [this, state = editor()->viewState(),
             place = shows != nullptr ? shows->placeKeeper() : std::function<void()>(),
             theme = services_.settings.theme(), appearance = services_.settings.appearance()] {
                if (place) {
                    place();
                } else {
                    editor()->showState(state);
                }
                services_.settings.previewTheme(theme);
                services_.settings.previewAppearance(appearance);
            };
        picker_->goToLine = [this](QStringView text) {
            const Document* shown = this->document();
            Viewer* viewer = shown != nullptr ? shown->viewer() : nullptr;
            return viewer != nullptr ? viewer->goToLine(text) : editor()->goToLine(text);
        };
    }
    if (mode == Picker::Mode::Everything) {
        picker_->articles = [this](const QString& query, bool only) {
            std::vector<Picker::Entry> found;
            for (const HelpHit& hit :
                 HelpBook::instance().find(query, services_.settings.keymap())) {
                if (!only && (!hit.good || found.size() == 3)) {
                    break;
                }
                found.push_back({.title = hit.article->title,
                                 .detail = tr("Help"),
                                 .run =
                                     [this, article = hit.article, query,
                                      position = static_cast<int>(found.size()) + 1] {
                                         countHelpSearch(query, article, position);
                                         Q_EMIT helpWanted(article->id);
                                     },
                                 .article = true});
            }
            return found;
        };
    }
    if (mode == Picker::Mode::Everything && folder_ != nullptr) {
        // The list of files is from the last time. A new one takes its place.
        connect(folder_.get(), &FolderModel::indexChanged, picker_.get(),
                [this, picker = picker_.get()] { picker->setFound(folderEntries()); });
    }
    connect(picker_.get(), &Picker::closed, this, [this] {
        picker_.reset();
        Q_EMIT pickerChanged();
    });
    Q_EMIT pickerChanged();
}

bool Workspace::isOn(CommandId command) const {
    return (command == CommandId::WrapLines && services_.settings.wrap()) ||
           (command == CommandId::ToggleSidebar && folder_ != nullptr && sidebar_shown_) ||
           (command == CommandId::GitChanges && services_.settings.gitChanges()) ||
           (command == CommandId::GitBlame && git_ != nullptr && git_->blameShown()) ||
           (command == CommandId::LineNumbers && services_.settings.lineNumbers()) ||
           (command == CommandId::SplitEditor && isSplit()) ||
           (command == CommandId::SyncScrolling && services_.settings.syncScrolling()) ||
           (command == CommandId::Preview && document() != nullptr &&
            document()->previewMode() == Document::PreviewOnly) ||
           (command == CommandId::PreviewToSide && document() != nullptr &&
            document()->previewMode() == Document::Beside) ||
           (command == CommandId::FollowFile && document() != nullptr && document()->follows()) ||
           (command == CommandId::AnnotationBar && marksOf(document()) != nullptr &&
            marksOf(document())->isOpen()) ||
           (command == CommandId::HexView && document() != nullptr && document()->showsHex()) ||
           (command == CommandId::MultiLine && editor() != nullptr && editor()->multiLine());
}

std::vector<Picker::Entry> Workspace::commandEntries(bool shortcuts) {
    std::vector<Picker::Entry> entries;
    for (const Command& command : commands()) {
        if (!shortcuts && (command.id == CommandId::Palette ||
                           (isForPdf(command.id) && marksOf(document()) == nullptr))) {
            continue;
        }
        const QString group = QCoreApplication::translate("Command", command.group);
        const QList<int> keys = services_.settings.keymap().keys(command);
        entries.push_back({.title = QCoreApplication::translate("Command", command.title),
                           .detail = shortcuts ? QString() : group,
                           .keys = keys.empty() ? QStringList() : key_caps(keys.front()),
                           .section = group,
                           .checked = !shortcuts && isOn(command.id),
                           // Later, when the editor has the keyboard again
                           .run = [this, id = command.id] {
                               QMetaObject::invokeMethod(
                                   this, [this, id] { run(id); }, Qt::QueuedConnection);
                           }});
    }
    return entries;
}

std::vector<Picker::Entry> Workspace::everything() {
    std::vector<Picker::Entry> entries;
    const QString home = QDir::homePath() + u'/';
    const auto folder = [&home](const QString& path) {
        if (is_remote(to_path(path))) {
            return shown_path(to_path(path).parent_path());
        }
        const QString full = QFileInfo(path).path();
        return full.startsWith(home) ? u"~/"_s + full.sliced(home.size())
                                     : (full + u'/' == home ? u"~"_s : full);
    };
    for (int i = 0; i < count(); ++i) {
        const Document* tab = documentAt(i);
        if (i != current_) {
            entries.push_back({.title = tab->name(),
                               .detail = tab->file().empty() ? tr("Tab") : folder(tab->path()),
                               .document = true,
                               .run = [this, tab = QPointer(tab)] { select(indexOf(tab)); },
                               .run_aside =
                                   [this, tab = QPointer(tab)] {
                                       countSplit("palette", [&] { showAside(indexOf(tab)); });
                                   }});
        }
    }
    for (const QString& path : services_.settings.recentFiles()) {
        const bool is_folder = path.endsWith(u'/');
        const QString file = is_folder ? path.chopped(1) : path;
        if (is_folder ? folder_ == nullptr || folder_->path() != file : find(to_path(path)) < 0) {
            entries.push_back({.title = QFileInfo(file).fileName() + (is_folder ? u"/"_s : u""_s),
                               .detail = folder(file),
                               .document = true,
                               .run = [this, path] { openRecent(path); },
                               .run_aside =
                                   [this, path, is_folder] {
                                       if (is_folder) {
                                           openRecent(path);
                                       } else {
                                           countSplit("palette", [&] { openAside(to_path(path)); });
                                       }
                                   }});
        }
    }
    std::ranges::move(commandEntries(false), std::back_inserter(entries));
    std::ranges::move(themeEntries(), std::back_inserter(entries));
    std::ranges::move(folderEntries(), std::back_inserter(entries));
    return entries;
}

// The files of the folder, which show as soon as the user types.
std::vector<Picker::Entry> Workspace::folderEntries() {
    std::vector<Picker::Entry> entries;
    const auto files = folder_ != nullptr ? folder_->files() : nullptr;
    if (files == nullptr) {
        return entries;
    }
    entries.reserve(files->entries.size());
    const QString root = folder_->path() + u'/';
    for (const FolderIndex::Entry& file : files->entries) {
        if (!file.folder) {
            const QString path = QString::fromStdString(file.path);
            const qsizetype name = path.lastIndexOf(u'/') + 1;
            entries.push_back({.title = path.sliced(name),
                               .detail = path.first(std::max<qsizetype>(0, name - 1)),
                               .document = true,
                               .only_found = true,
                               .run = [this, path = root + path] { openFile(to_path(path)); },
                               .run_aside =
                                   [this, path = root + path] {
                                       countSplit("palette", [&] { openAside(to_path(path)); });
                                   }});
        }
    }
    return entries;
}

std::vector<Picker::Entry> Workspace::themeEntries() {
    std::vector<Picker::Entry> entries;
    Settings& settings = services_.settings;
    for (const char* name : Theme::names()) {
        QString title = QString::fromUtf8(name);
        const QString id = title;
        title[0] = title.at(0).toUpper();
        entries.push_back({.title = tr("Theme: %1").arg(title),
                           .detail = QCoreApplication::translate("Command", "View"),
                           .checked = settings.theme() == id,
                           .run = [&settings, id] { settings.setTheme(id); },
                           .preview = [&settings, id] { settings.previewTheme(id); }});
    }
    using Appearance = Settings::Appearance;
    for (const auto& [appearance, title] :
         {std::pair(Appearance::System, tr("Appearance: Like the Desktop")),
          std::pair(Appearance::Light, tr("Appearance: Light")),
          std::pair(Appearance::Dark, tr("Appearance: Dark"))}) {
        entries.push_back(
            {.title = title,
             .detail = QCoreApplication::translate("Command", "View"),
             .checked = settings.appearance() == appearance,
             .run = [&settings, appearance] { settings.setAppearance(appearance); },
             .preview = [&settings, appearance] { settings.previewAppearance(appearance); }});
    }
    using Wanted = Settings::Motion;
    for (const auto& [motion, title] : {std::pair(Wanted::System, tr("Motion: Like the Desktop")),
                                        std::pair(Wanted::Full, tr("Motion: Full")),
                                        std::pair(Wanted::Reduced, tr("Motion: Reduced")),
                                        std::pair(Wanted::Off, tr("Motion: Off"))}) {
        entries.push_back({.title = title,
                           .detail = QCoreApplication::translate("Command", "View"),
                           .checked = settings.motion() == motion,
                           .run = [&settings, motion] { settings.setMotion(motion); }});
    }
    entries.push_back(
        {.title = tr("Typing Animations"),
         .detail = QCoreApplication::translate("Command", "View"),
         .checked = settings.typingAnimations(),
         .run = [&settings] { settings.setTypingAnimations(!settings.typingAnimations()); }});
    entries.push_back(
        {.title = tr("Smart Markdown"),
         .detail = QCoreApplication::translate("Command", "Edit"),
         .checked = settings.smartMarkdown(),
         .run = [&settings] { settings.setSmartMarkdown(!settings.smartMarkdown()); }});
    return entries;
}

std::vector<Picker::Entry> Workspace::shortcutEntries() {
    std::vector<Picker::Entry> entries = commandEntries(true);
    std::erase_if(entries, [](const Picker::Entry& entry) { return entry.keys.isEmpty(); });
    for (const FixedKey& key : fixed_keys()) {
        entries.push_back({.title = QCoreApplication::translate("Command", key.title),
                           .keys = QCoreApplication::translate("Command", key.keys).split(u' '),
                           .section = QCoreApplication::translate("Command", key.group)});
    }
    // Each group once, in the order of the commands.
    QStringList groups;
    for (const Picker::Entry& entry : entries) {
        if (!groups.contains(entry.section)) {
            groups.append(entry.section);
        }
    }
    std::ranges::stable_sort(
        entries, {}, [&](const Picker::Entry& entry) { return groups.indexOf(entry.section); });
    return entries;
}

std::vector<Picker::Entry> Workspace::languageEntries() {
    std::vector<Picker::Entry> entries;
    Document* document = this->document();
    if (document == nullptr) {
        return entries;
    }
    for (const Language& language : languages()) {
        const QStringList extensions =
            QString::fromUtf8(language.extensions).split(u' ', Qt::SkipEmptyParts);
        const QStringList files = QString::fromUtf8(language.files).split(u' ', Qt::SkipEmptyParts);
        const QStringList shown = extensions.isEmpty() ? files : extensions;
        entries.push_back(
            {.title = QString::fromUtf8(language.name),
             .detail = shown.first(std::min<qsizetype>(shown.size(), 4)).join(u"  "),
             .names = extensions + files + QStringList{QString::fromUtf8(language.name)},
             .checked = &language == &document->language(),
             .run =
                 [document = QPointer(document), &language] {
                     if (document != nullptr) {
                         document->setLanguage(language);
                     }
                 },
             .preview =
                 [document = QPointer(document), &language] {
                     if (document != nullptr) {
                         document->setLanguage(language);
                     }
                 }});
    }
    return entries;
}

// ---------------------------------------------------------------- commands

void Workspace::run(CommandId command) {
    Settings& settings = services_.settings;
    Document* document = this->document();
    const auto nothing = [](bool) {};
    if (command == CommandId::Find || command == CommandId::Replace) {
        count_use("find_open", {{"replace", command == CommandId::Replace}});
    }
    if (document != nullptr && document->viewer() != nullptr && document->viewer()->run(command)) {
        return;
    }
    if (Preview* preview = document != nullptr ? document->preview() : nullptr;
        preview != nullptr &&
        (document->previewMode() == Document::PreviewOnly || preview->isFocused())) {
        if (preview->run(command)) {
            return;
        }
        if (Viewer::isForText(command)) {
            document->previewMode() == Document::PreviewOnly ? showPreview(Document::TextOnly)
                                                             : Q_EMIT editorWanted();
        }
    }
    countCommand(command);
    switch (command) {
    case CommandId::NewTab:
        newTab();
        break;
    case CommandId::NewWindow:
        Q_EMIT newWindowWanted();
        break;
    case CommandId::Open:
        openWithDialog();
        break;
    case CommandId::OpenFolder:
        openFolderWithDialog();
        break;
    case CommandId::OpenRemote:
        openPicker(Picker::Mode::Remote);
        break;
    case CommandId::Save:
        if (document != nullptr && document->loaded()) {
            saveDocument(document, nothing);
        }
        break;
    case CommandId::SaveAs:
        if (document != nullptr && document->loaded()) {
            saveAs(document, nothing);
        }
        break;
    case CommandId::Revert:
        if (document != nullptr) {
            document->revert();
        }
        break;
    case CommandId::CloseTab:
        close(current_);
        break;
    case CommandId::CloseWindow:
        Q_EMIT closeWindow();
        break;
    case CommandId::Quit:
        Q_EMIT quitWanted();
        break;
    case CommandId::NextTab:
        stepTab(1);
        break;
    case CommandId::PreviousTab:
        stepTab(-1);
        break;
    case CommandId::MoveTabToNewWindow:
        Q_EMIT moveToNewWindow(current_);
        break;
    case CommandId::SplitEditor:
        countSplit("command", [this] { split(); });
        break;
    case CommandId::FocusLeft:
    case CommandId::FocusRight:
        if (Preview* preview = document != nullptr ? document->preview() : nullptr;
            preview != nullptr && document->previewMode() == Document::Beside &&
            preview->isFocused() == (command == CommandId::FocusLeft)) {
            command == CommandId::FocusLeft ? Q_EMIT editorWanted() : Q_EMIT preview->focusWanted();
            break;
        }
        if (isSplit() && beside_left_ == (command == CommandId::FocusLeft)) {
            activateOther();
        }
        break;
    case CommandId::MoveTabToOtherSide:
        if (!isSplit()) {
            countSplit("command", [this, document] { showOn(document, false); });
            break;
        }
        [[fallthrough]];
    case CommandId::SwapSides:
        swapSides();
        break;
    case CommandId::MergeWindows:
        Q_EMIT mergeWanted();
        break;
    case CommandId::Find:
    case CommandId::Replace:
        if (Search* search = makeSearch()) {
            search->openBar(command == CommandId::Replace);
        }
        break;
    case CommandId::FindNext:
        if (Search* search = makeSearch()) {
            search->next();
        }
        break;
    case CommandId::FindPrevious:
        if (Search* search = makeSearch()) {
            search->previous();
        }
        break;
    case CommandId::ShowSelection:
        if (editor() != nullptr) {
            editor()->showSelection();
        }
        break;
    case CommandId::UseSelectionForFind:
        if (Search* search = makeSearch()) {
            search->useSelection();
        }
        break;
    case CommandId::Palette:
        openPicker(Picker::Mode::Everything);
        break;
    case CommandId::Help:
        Q_EMIT helpWanted({});
        break;
    case CommandId::Settings:
        Q_EMIT settingsWanted();
        break;
    case CommandId::Shortcuts:
        openPicker(Picker::Mode::Shortcuts);
        break;
    case CommandId::PickLanguage:
        openPicker(Picker::Mode::Languages);
        break;
    case CommandId::GoToLine:
        if (picker_ == nullptr || picker_->mode() != Picker::Mode::Everything) {
            openPicker(Picker::Mode::Everything);
        }
        picker_->setText(u":"_s);
        break;
    case CommandId::Undo:
    case CommandId::Redo:
    case CommandId::Cut:
    case CommandId::Copy:
    case CommandId::Paste:
    case CommandId::SelectAll:
    case CommandId::ShiftRight:
    case CommandId::ShiftLeft:
    case CommandId::InsertTab:
    case CommandId::ToggleComment:
    case CommandId::UpperCase:
    case CommandId::LowerCase:
    case CommandId::Capitalize:
    case CommandId::AddCaretAbove:
    case CommandId::AddCaretBelow:
    case CommandId::MultiLine:
    case CommandId::Fold:
    case CommandId::Unfold:
    case CommandId::FoldAll:
    case CommandId::UnfoldAll:
    case CommandId::ShowBlame:
    case CommandId::ShowChange:
    case CommandId::NextChange:
    case CommandId::PreviousChange:
    case CommandId::RevertChange:
        if (editor() != nullptr) {
            editor()->run(command);
        }
        break;
    case CommandId::AnnotationBar: // only for a PDF, which has run it already
    case CommandId::Highlight:
    case CommandId::Underline:
    case CommandId::Strikethrough:
    case CommandId::AddNote:
    case CommandId::AddTextBox:
    case CommandId::Pen:
        break;
    case CommandId::FormatDocument:
        if (editor() != nullptr && document != nullptr) {
            document->formatText(editor()->selections(),
                                 {.anchor = editor()->anchor(), .caret = editor()->caret()},
                                 folder_ != nullptr ? folder_->root() : std::filesystem::path());
        }
        break;
    case CommandId::ToggleSidebar:
        if (folder_ != nullptr) {
            setSidebarShown(!sidebar_shown_);
        }
        break;
    case CommandId::FocusSidebar:
        if (sidebar_active_) {
            Q_EMIT editorWanted();
        } else if (folder_ != nullptr) {
            setSidebarShown(true);
            Q_EMIT sidebarWanted();
        }
        break;
    case CommandId::WrapLines:
        settings.setWrap(!settings.wrap());
        break;
    case CommandId::Preview:
        showPreview(document != nullptr && document->previewMode() == Document::PreviewOnly
                        ? Document::TextOnly
                        : Document::PreviewOnly);
        break;
    case CommandId::PreviewToSide:
        showPreview(document != nullptr && document->previewMode() == Document::Beside
                        ? Document::TextOnly
                        : Document::Beside);
        break;
    case CommandId::SyncScrolling:
        settings.setSyncScrolling(!settings.syncScrolling());
        break;
    case CommandId::FollowFile:
        toggleFollowing();
        break;
    case CommandId::HexView:
        toggleHex();
        break;
    case CommandId::HexEditing:
        toggleHexEditing();
        break;
    case CommandId::LineNumbers:
        settings.setLineNumbers(!settings.lineNumbers());
        break;
    case CommandId::GitChanges:
        settings.setGitChanges(!settings.gitChanges());
        break;
    case CommandId::GitBlame:
        if (git_ != nullptr) {
            git_->setBlameShown(!git_->blameShown());
        }
        break;
    case CommandId::ZoomIn:
        settings.zoomBy(zoom_step);
        break;
    case CommandId::ZoomOut:
        settings.zoomBy(1 / zoom_step);
        break;
    case CommandId::ZoomReset:
        settings.setZoom(1);
        break;
    case CommandId::FullScreen:
        Q_EMIT fullScreenWanted();
        break;
    }
}

void Workspace::countSidebarFind() {
    count_use("sidebar_find_open");
}

void Workspace::countSplit(const char* source, const std::function<void()>& open) {
    const bool before = isSplit();
    open();
    if (!before && isSplit()) {
        count_use("split_open", {{"kind", "tabs"}, {"source", source}});
    }
}

void Workspace::countHelpSearch(const QString& query, const HelpArticle* article, int position) {
    HelpBook::instance().count(query, services_.settings.keymap(), "palette", article, position);
}

void Workspace::countCommand(CommandId command) {
    const Document* const document = this->document();
    switch (command) {
    case CommandId::Palette:
        if (picker_ == nullptr) {
            count_use("palette_open", {{"kind", "palette"}});
        }
        break;
    case CommandId::GoToLine:
        count_use("palette_open", {{"kind", "go_to_line"}});
        break;
    case CommandId::PickLanguage:
        if (picker_ == nullptr) {
            count_use("palette_open", {{"kind", "language"}});
        }
        break;
    case CommandId::Shortcuts:
        if (picker_ == nullptr) {
            count_use("screen_view", {{"screen", "Keyboard Shortcuts"}});
        }
        break;
    case CommandId::PreviewToSide:
        if (document != nullptr && !document->previewName().isEmpty() && !document->isRemote() &&
            document->previewMode() != Document::Beside) {
            count_use("split_open", {{"kind", "preview"}, {"source", "command"}});
        }
        break;
    case CommandId::GitBlame:
        if (git_ != nullptr) {
            count_use("git_blame", {{"on", !git_->blameShown()}});
        }
        break;
    default:
        break;
    }
}

void Workspace::runCommand(const QString& name) {
    const auto found = std::ranges::find(
        commands(), name, [](const Command& c) { return QLatin1StringView(c.name); });
    if (found != commands().end()) {
        run(found->id);
    }
}

QStringList Workspace::keysOf(const QString& name) const {
    const auto found = std::ranges::find(
        commands(), name, [](const Command& c) { return QLatin1StringView(c.name); });
    const QList<int> keys =
        found != commands().end() ? services_.settings.keymap().keys(*found) : QList<int>();
    return keys.empty() ? QStringList() : key_caps(keys.front());
}

QStringList Workspace::recentFiles() const {
    return services_.settings.recentFiles();
}

QString Workspace::nameOfRecent(const QString& path) {
    const std::filesystem::path file = to_path(path.endsWith(u'/') ? path.chopped(1) : path);
    const auto place = remote_place(file);
    QString name = QString::fromStdString(file.filename().string());
    if (!place) {
        return name;
    }
    const QString host = QString::fromStdString(place->host);
    return place->path == "/" ? host + u":/"_s : name + u" · "_s + host;
}

void Workspace::openRecent(const QString& path) {
    if (path.endsWith(u'/')) {
        Q_EMIT folderWanted(to_path(path));
        return;
    }
    openFile(to_path(path));
}

bool Workspace::handleKey(const QKeyEvent& event) {
    if (!questions_.empty()) {
        return false;
    }
    if (event.modifiers() == Qt::AltModifier && event.key() >= Qt::Key_1 &&
        event.key() <= Qt::Key_9) {
        select(std::min(event.key() - Qt::Key_1, count() - 1));
        return true;
    }
    const Command* command = services_.settings.keymap().command(event.keyCombination());
    if (command != nullptr && sidebar_active_ && folder_ != nullptr && picker_ == nullptr) {
        // The sidebar has a search of its own.
        if (command->id == CommandId::Find) {
            Q_EMIT folderSearchWanted();
            return true;
        }
        if (command->id == CommandId::FindNext || command->id == CommandId::FindPrevious) {
            folder_->nextMatch(command->id == CommandId::FindNext);
            return true;
        }
    }
    if (command != nullptr && !command->by_focus) {
        const bool for_picker =
            command->id == CommandId::Palette || command->id == CommandId::OpenRemote ||
            command->id == CommandId::Shortcuts || command->id == CommandId::PickLanguage ||
            command->id == CommandId::GoToLine;
        if (picker_ != nullptr && !for_picker) {
            picker_->cancel();
        }
        run(command->id);
        return true;
    }
    // Copy, undo and their like belong to the field or the editor with the keyboard. What only
    // shows a file has no keys for them.
    const auto* const window = qobject_cast<QQuickWindow*>(window_.data());
    const QQuickItem* const item = window != nullptr ? window->activeFocusItem() : nullptr;
    const Document* const document = this->document();
    if (command != nullptr && item != nullptr && !sidebar_active_ && picker_ == nullptr &&
        !item->flags().testFlag(QQuickItem::ItemAcceptsInputMethod) && document != nullptr &&
        (document->viewer() != nullptr || document->preview() != nullptr)) {
        run(command->id);
        return true;
    }
    return false;
}

} // namespace ord
