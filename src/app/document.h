// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/file.h"
#include "core/recovery.h"
#include "core/text_buffer.h"

#include <QObject>
#include <QTimer>
#include <QtQmlIntegration/qqmlintegration.h>

#include <future>
#include <thread>

namespace ord {

class Storage;
using LoadedFile = std::expected<FileContent, std::error_code>;

// What a view needs to show a document again where it was.
struct ViewState {
    Selections selections{{}};
    std::size_t primary = 0;
    std::size_t top = 0;   // offset of the first visible row
    double top_hidden = 0; // height of the part of this row that is above the view
    double scroll_x = 0;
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

public:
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
    // Brings back unsaved text. Takes over the copy with this id.
    void recover(const std::string& id, const RecoveryCopy& copy);

    bool loaded() const { return loaded_; }
    const TextBuffer& buffer() const { return buffer_; }
    const Text& text() const { return buffer_.text(); }
    const std::filesystem::path& file() const { return file_; }
    TextFormat format() const { return format_; }
    bool modified() const { return modified_; }
    bool saving() const { return saves_ > 0; }

    QString name() const;
    QString path() const;
    QString error() const { return error_; }

    void edit(std::span<const Edit> edits, Selections before);
    void setSelectionsAfter(Selections after) { buffer_.set_selections_after(std::move(after)); }
    void sealUndoStep() { buffer_.seal_undo_step(); }
    void undo();
    void redo();
    // Undo does not change the encoding back. Line breaks of a mixed text become equal.
    void setFormat(TextFormat format);

    enum class IfChanged : std::uint8_t { Ask, Overwrite };
    // Ends with saved() or saveFailed(). A document without a file needs saveAs().
    void save(IfChanged if_changed = IfChanged::Ask);
    void saveAs(const std::filesystem::path& file);
    // Reads the file again, as a step that can be undone.
    void revert();
    // Reads the file again if another program changed it and there are no unsaved changes.
    void checkDisk();
    // The user gives up the unsaved changes, or there are none.
    void discardRecovery();
    // Writes the recovery copy now.
    void keepRecovery();

    ViewState view;

Q_SIGNALS:
    void loadedChanged();
    void fileChanged();
    void errorChanged();
    void modifiedChanged();
    void formatChanged();
    // After each edit, with the text before it. Not after load.
    void edited(const ord::Text& old, const ord::Change& change);
    // After undo and redo.
    void selectionsRestored(const ord::Selections& selections);
    void saved();
    void saveFailed(ord::SaveError error);

private:
    void show(const LoadedFile& content);
    void replaceBy(const FileContent& content, CommonParts same);
    void reload(bool only_if_changed);
    void write(const std::filesystem::path& file, std::optional<FileStamp> expected);
    void textChanged(const Text& old, const Change& change);
    void updateModified();
    void setFile(const std::filesystem::path& file);
    // Runs `work` on the storage thread, and `then` with the result here, if this still exists.
    template <typename Work, typename Then>
    void inBackground(Work work, Then then);

    Storage* storage_;
    TextBuffer buffer_;
    std::filesystem::path file_;
    TextFormat format_;
    FileStamp stamp_;
    Text saved_text_;
    TextFormat saved_format_;
    bool loaded_ = false;
    bool modified_ = false;
    bool recovered_ = false; // the text comes from a copy, so the file has another one
    int saves_ = 0;
    QString error_;

    QTimer recovery_timer_;
    std::string recovery_id_; // empty: no copy on the disk
    std::future<LoadedFile> content_;
    std::jthread waiter_; // waits for a file that takes long to load
};

} // namespace ord
