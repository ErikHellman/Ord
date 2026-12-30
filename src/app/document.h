// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/file.h"
#include "core/folding.h"
#include "core/language.h"
#include "core/recovery.h"
#include "core/text_buffer.h"
#include "preview.h"
#include "viewer.h"

#include <QObject>
#include <QTimer>
#include <QtQmlIntegration/qqmlintegration.h>

#include <future>
#include <thread>

namespace ord {

class Highlighter;
class LargeFile;
class RemoteLog;
class Storage;
struct RemoteError;
struct RemoteFile;
using LoadedFile = std::expected<FileContent, std::error_code>;

// What a view needs to show a document again where it was.
struct ViewState {
    Selections selections{{}};
    std::size_t primary = 0;
    std::size_t top = 0;   // offset of the first visible row
    double top_hidden = 0; // height of the part of this row that is above the view
    double scroll_x = 0;
    std::vector<Fold> folds;
};

// An open text: its undo steps, its file, and the recovery copy of unsaved changes.
class Document : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the window")
    Q_PROPERTY(QString name READ name NOTIFY fileChanged FINAL)
    Q_PROPERTY(QString path READ path NOTIFY fileChanged FINAL)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged FINAL)
    Q_PROPERTY(bool loaded READ loaded NOTIFY loadedChanged FINAL)
    Q_PROPERTY(bool modified READ modified NOTIFY modifiedChanged FINAL)
    Q_PROPERTY(bool saving READ saving NOTIFY savingChanged FINAL)
    // An untitled document that never had any text
    Q_PROPERTY(bool unused READ unused NOTIFY unusedChanged FINAL)
    // Shows the file in place of the editor, or null
    Q_PROPERTY(ord::Viewer* viewer READ viewer NOTIFY viewerChanged FINAL)
    // Shows the text in another way, or null if nobody has asked for it
    Q_PROPERTY(ord::Preview* preview READ preview NOTIFY previewChanged FINAL)
    Q_PROPERTY(ord::Document::PreviewMode previewMode READ previewMode NOTIFY previewChanged FINAL)
    // "Preview" or "Table", or empty if this text has none
    Q_PROPERTY(QString previewName READ previewName NOTIFY previewChanged FINAL)
    // What the file can show in place of its bytes, if there is a switch for that
    Q_PROPERTY(QString switchName READ switchName NOTIFY viewerChanged FINAL)
    Q_PROPERTY(bool showsHex READ showsHex NOTIFY viewerChanged FINAL)
    // For the status bar
    Q_PROPERTY(QString languageName READ languageName NOTIFY languageChanged FINAL)
    Q_PROPERTY(QString indentationName READ indentationName NOTIFY indentationChanged FINAL)
    Q_PROPERTY(QString encodingName READ encodingName NOTIFY formatChanged FINAL)
    Q_PROPERTY(QString lineEndingName READ lineEndingName NOTIFY formatChanged FINAL)
    // Why a command did nothing, until the next edit. The line is 0 if it has no place.
    Q_PROPERTY(QString problem READ problem NOTIFY problemChanged FINAL)
    Q_PROPERTY(int problemLine READ problemLine NOTIFY problemChanged FINAL)
    Q_PROPERTY(int problemColumn READ problemColumn NOTIFY problemChanged FINAL)
    // The path for people
    Q_PROPERTY(QString shownPath READ shownPath NOTIFY fileChanged FINAL)
    // For a file on another computer: its host, and what shows while there is no text
    Q_PROPERTY(QString host READ host NOTIFY fileChanged FINAL)
    Q_PROPERTY(ord::Document::RemoteState remoteState READ remoteState NOTIFY remoteChanged FINAL)
    Q_PROPERTY(QString remoteProblem READ remoteProblem NOTIFY remoteChanged FINAL)
    Q_PROPERTY(bool maySudo READ maySudo NOTIFY remoteChanged FINAL)
    Q_PROPERTY(bool sudo READ sudo NOTIFY remoteChanged FINAL)

public:
    enum PreviewMode : std::uint8_t { TextOnly, PreviewOnly, Beside };
    Q_ENUM(PreviewMode)

    enum RemoteState : std::uint8_t { Here, NotConnected, Connecting, NotLoaded };
    Q_ENUM(RemoteState)

    // Without a storage, for tests of views, nothing is read or written.
    explicit Document(Storage* storage = nullptr, QObject* parent = nullptr);
    ~Document() override;

    // An untitled document.
    void create(Text text = {});
    // Reads the file. One that does not exist gives an empty document that a save creates.
    void open(const std::filesystem::path& file);
    // The same, for a file that is already being read. Waits a moment for it, so that a small
    // file is in the first frame.
    void open(const std::filesystem::path& file, std::future<LoadedFile> content);
    // The file has a tab, but it is not read before one of the functions around this one.
    void expect(const std::filesystem::path& file) { setFile(file); }
    // The same, and openNow() reads it when somebody looks at it for the first time.
    void openLater(const std::filesystem::path& file, bool read_only);
    void openNow();
    // The same for a file on a host, which openNow() does not connect to by itself.
    Q_INVOKABLE void connectNow() { openRemote(sudo_); }
    Q_INVOKABLE void connectWithSudo() { openRemote(true); }
    Q_INVOKABLE void cancelConnection();
    bool isRemote() const;
    QString host() const;
    QString shownPath() const;
    RemoteState remoteState() const { return remote_state_; }
    QString remoteProblem() const { return remote_problem_; }
    bool maySudo() const { return may_sudo_; }
    bool sudo() const { return sudo_; }
    // Why the last save on a host failed
    const RemoteError* remoteError() const { return remote_error_.get(); }
    // The end of the file as it grows, or the editor again
    void setFollows(bool follows);
    bool follows() const;
    // Shows a large file, or a growing file with the output of a program, without reading it.
    void openReadOnly(const std::filesystem::path& file);
    // The bytes of the file, or its text again. Forgets changes that are not saved.
    void showHex(bool shown);
    bool showsHex() const;

    Preview* preview() const { return preview_mode_ != TextOnly ? preview_ : nullptr; }
    PreviewMode previewMode() const { return preview_mode_; }
    QString previewName() const;
    QString switchName() const { return switch_name_; }
    // Has no effect on a text without a preview.
    void setPreviewMode(PreviewMode mode);
    void follow(const std::filesystem::path& stream);
    // Goes from the viewer to the editor.
    Q_INVOKABLE void editLarge();
    Viewer* viewer() const { return viewer_; }
    // Brings back unsaved text. Takes over the copy with this id.
    void recover(const std::string& id, const RecoveryCopy& copy);

    bool loaded() const { return loaded_; }
    const TextBuffer& buffer() const { return buffer_; }
    const Text& text() const { return buffer_.text(); }
    const std::filesystem::path& file() const { return file_; }
    TextFormat format() const { return format_; }
    bool modified() const { return modified_; }
    bool saving() const { return saves_ > 0; }
    bool unused() const {
        return loaded_ && !used_ && file_.empty() && text().empty() && viewer_ == nullptr;
    }

    QString name() const;
    QString path() const;
    QString error() const { return error_; }

    const Language& language() const { return *language_; }
    // From now on the name of the file has no effect.
    // If it is not `chosen`, the name still decides.
    void setLanguage(const Language& language, bool chosen = true);
    bool languageChosen() const { return language_chosen_; }
    // The first of these that says something: the choice of the user, .editorconfig, the text,
    // the language, the settings.
    Indentation indentation() const { return indentation_; }
    void setIndentation(Indentation chosen);
    void setDefaultIndentation(Indentation indentation);
    const EditorConfig& editorConfig() const { return editor_config_; }

    // The syntax colors
    Highlighter& highlighter() { return *highlighter_; }

    QString languageName() const;
    QString indentationName() const { return nameOf(indentation_); }
    QString encodingName() const { return nameOf(format_); }
    QString lineEndingName() const { return nameOf(format_.line_ending); }
    static QString nameOf(Indentation indentation);
    static QString nameOf(TextFormat format); // its encoding
    static QString nameOf(LineEnding ending);

    void edit(std::span<const Edit> edits, Selections before);
    void setSelectionsAfter(Selections after) { buffer_.set_selections_after(std::move(after)); }
    void sealUndoStep() { buffer_.seal_undo_step(); }
    void undo();
    void redo();
    // Undo does not change the encoding back. Line breaks of a mixed text become equal.
    void setFormat(TextFormat format);

    // Lays out the selected text, or all of it. Ends with formatted(), with a problem, or with
    // nothing if the layout is right. A document without a file has the rules of `folder`.
    void formatText(const Selections& selections, Selection selection,
                    const std::filesystem::path& folder);
    QString problem() const { return problem_; }
    int problemLine() const { return problem_line_; }
    int problemColumn() const { return problem_column_; }
    Q_INVOKABLE void forgetProblem() { setProblem({}, {}); }

    enum class IfChanged : std::uint8_t { Ask, Overwrite };
    // Ends with saved() or saveFailed(). A document without a file needs saveAs().
    void save(IfChanged if_changed = IfChanged::Ask);
    // The last save again, as the administrator of the host
    void saveWithSudo();
    void saveAs(const std::filesystem::path& file);
    // The file has this name now.
    void fileMoved(const std::filesystem::path& file) { setFile(file); }
    // Reads the file again, as a step that can be undone.
    void revert();
    // Reads the file again if another program changed it and there are no unsaved changes.
    void checkDisk();
    // The user gives up the unsaved changes, or there are none.
    void discardRecovery();
    // Writes the recovery copy now.
    void keepRecovery() { keepRecovery({}); }
    void keepRecovery(const std::function<void(bool kept)>& then);
    // At a quit. If this works, nothing asks about this text until stay().
    void keepForNextLaunch(const std::function<void(bool kept)>& then);
    void stay() { leaves_ = false; }
    bool leaves() const { return leaves_; }
    // The name of the copy, or empty
    const std::string& recoveryId() const { return recovery_id_; }
    // It has no place in the next launch: a command waits for it, or it is live output.
    bool isPassing() const { return !kept_.empty() || (viewer_ != nullptr && file_.empty()); }

    // Shows this place when the file is loaded, in place of the one from the last time.
    void showPlace(std::size_t line, std::size_t column);
    // For the next time that this file opens.
    void rememberPlace();
    // Lives until the document is closed: a command that waits for it.
    void keep(std::shared_ptr<const void> until_closed) {
        kept_.push_back(std::move(until_closed));
    }

    ViewState view;

Q_SIGNALS:
    void loadedChanged();
    void viewerChanged();
    void previewChanged();
    void recoveryChanged();
    void fileChanged();
    void errorChanged();
    void modifiedChanged();
    void savingChanged();
    void unusedChanged();
    void remoteChanged();
    void isRemoteFolder(); // The path leads to a folder, which has no text.
    void formatChanged();
    void languageChanged();
    void indentationChanged();
    // After each edit, with the text before it. Not after load.
    void edited(const ord::Text& old, const ord::Change& change);
    // After undo and redo.
    void selectionsRestored(const ord::Selections& selections);
    void formatted();
    void problemChanged();
    void saved();
    void saveFailed(ord::SaveError error);

private:
    struct FormatJob;
    static void runFormat(FormatJob& job);
    void useFormat(const FormatJob& job);
    void setProblem(const QString& message, std::optional<std::size_t> offset);
    void show(const LoadedFile& content);
    void setViewer(Viewer* viewer);
    QString switch_name_;
    void showBytes();
    void updatePreview();
    // `prepare` runs before the file shows.
    void openLarge(const std::filesystem::path& file, bool stream,
                   const std::function<void(LargeFile&)>& prepare = {});
    void openRemote(bool sudo);
    void showRemote(const RemoteFile& file);
    void failRemote(const QString& problem, bool may_sudo);
    void setRemoteState(RemoteState state);
    void followRemote();
    void setSudo(bool sudo);
    void writeRemote(const std::filesystem::path& file, std::optional<FileStamp> expected);
    void saveEnded(const std::filesystem::path& file, const Text& text, TextFormat format,
                   const std::expected<FileStamp, SaveError>& stamp);
    void reloadRemote(bool only_if_changed);
    void replaceBy(const FileContent& content, CommonParts same);
    void reload(bool only_if_changed);
    void write(const std::filesystem::path& file, std::optional<FileStamp> expected);
    void textChanged(const Text& old, const Change& change);
    void updateModified();
    void watchChanges(Viewer* viewer);
    void detectLanguage();
    void detectIndentation();
    void updateIndentation();
    void readEditorConfig();
    void setFile(const std::filesystem::path& file);
    void countOpen(std::uintmax_t bytes);
    void findPlace();
    void setPlace(std::size_t line, std::size_t column);
    // Runs `work` on the storage thread, and `then` with the result here, if this still exists.
    template <typename Work, typename Then>
    void inBackground(Work work, Then then);

    Storage* storage_;
    Highlighter* highlighter_;   // a child
    Viewer* viewer_ = nullptr;   // a child
    Preview* preview_ = nullptr; // a child, which stays for the next time
    PreviewMode preview_mode_ = TextOnly;
    std::uint8_t preview_kind_ = 0; // Preview::Kind
    TextBuffer buffer_;
    std::filesystem::path file_;
    TextFormat format_;
    FileStamp stamp_;
    Text saved_text_;
    TextFormat saved_format_;
    bool loaded_ = false;
    bool counts_ = true; // It opens because the user wants it, and not with the last session.
    bool waits_ = false; // for openNow()
    bool waits_read_only_ = false; // with the viewer then
    bool leaves_ = false;
    bool modified_ = false;
    bool used_ = false;
    bool recovered_ = false; // the text comes from a copy, so the file has another one
    int saves_ = 0;
    RemoteState remote_state_ = Here;
    QString remote_problem_;
    std::unique_ptr<RemoteError> remote_error_;
    bool may_sudo_ = false;
    bool sudo_ = false;
    bool tries_sudo_ = false; // for this save
    IfChanged if_changed_ = IfChanged::Ask;
    RemoteLog* log_ = nullptr; // a child
    const Language* language_ = &plain_text();
    bool language_chosen_ = false;
    std::optional<Indentation> chosen_indentation_;
    std::optional<Indentation> detected_indentation_;
    EditorConfig editor_config_;
    Indentation default_indentation_;
    Indentation indentation_;
    QString error_;
    std::pair<std::size_t, std::size_t> wanted_place_; // a line and a column, or 0
    std::vector<std::shared_ptr<const void>> kept_;
    QTimer disk_timer_; // after a change in the folder of the file

    QString problem_;
    int problem_line_ = 0;
    int problem_column_ = 0;
    bool formatting_ = false;
    std::jthread formatter_;

    QTimer recovery_timer_;
    std::string recovery_id_; // empty: no copy on the disk
    std::future<LoadedFile> content_;
    std::jthread waiter_; // waits for a file that takes long to load
};

} // namespace ord
