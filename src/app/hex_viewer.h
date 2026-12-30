// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/hex_file.h"
#include "viewer.h"
#include "worker.h"

namespace ord {

class HexViewer;

// Find in the bytes. It has the names of Search, so that the same bar shows it.
class HexFind : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the file")
    Q_PROPERTY(bool open READ isOpen NOTIFY openChanged FINAL)
    Q_PROPERTY(bool replaceOpen READ replaceOpen CONSTANT FINAL)
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY queryChanged FINAL)
    Q_PROPERTY(bool matchCase READ matchCase WRITE setMatchCase NOTIFY queryChanged FINAL)
    // The text is bytes in hex, such as "FF D8 FF".
    Q_PROPERTY(bool bytes READ bytes WRITE setBytes NOTIFY queryChanged FINAL)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged FINAL)
    Q_PROPERTY(bool failed READ failed NOTIFY statusChanged FINAL)

public:
    explicit HexFind(HexViewer* viewer) : viewer_(viewer) {}
    ~HexFind() override { stop_.request_stop(); }

    bool isOpen() const { return open_; }
    static bool replaceOpen() { return false; }
    QString text() const { return text_; }
    void setText(const QString& text);
    bool matchCase() const { return match_case_; }
    void setMatchCase(bool match_case);
    bool bytes() const { return bytes_; }
    void setBytes(bool bytes);
    QString status() const { return status_; }
    bool failed() const { return failed_; }

    void openBar();
    Q_INVOKABLE void close();
    Q_INVOKABLE void next();
    Q_INVOKABLE void previous();

Q_SIGNALS:
    void openChanged();
    void queryChanged();
    void statusChanged();
    void focusWanted();

private:
    void changed();
    void look(std::uint64_t from, bool forward);
    void tell(const QString& status, bool failed);

    HexViewer* viewer_;
    QString text_;
    bool match_case_ = false;
    bool bytes_ = false;
    bool open_ = false;
    QString status_;
    bool failed_ = false;
    std::stop_source stop_;
    Worker worker_;
};

// The bytes of a file. They change only after the user has turned that on.
class HexViewer : public Viewer {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the document")
    Q_PROPERTY(ord::HexFind* find READ find CONSTANT FINAL)
    Q_PROPERTY(QString size READ sizeText NOTIFY bytesChanged FINAL)
    // "0x1F (31)"
    Q_PROPERTY(QString place READ place NOTIFY caretChanged FINAL)
    // For screen readers: the byte and its place
    Q_PROPERTY(QString spoken READ spoken NOTIFY caretChanged FINAL)
    // "16 bytes", or nothing
    Q_PROPERTY(QString selection READ selectionText NOTIFY caretChanged FINAL)
    Q_PROPERTY(bool editing READ isEditing WRITE setEditing NOTIFY editingChanged FINAL)

public:
    enum class Column : std::uint8_t { Hex, Text };

    HexViewer(std::filesystem::path file, HexFile bytes, QObject* parent = nullptr);

    QString page() const override { return QStringLiteral("HexPage.qml"); }
    bool run(CommandId command) override;
    Picker::LineAnswer goToLine(QStringView text) override;
    std::function<void()> placeKeeper() override;
    bool isModified() const override { return bytes_.is_modified(); }
    Saver saver() const override;
    void saved(const std::filesystem::path& file) override;
    void checkDisk() override;

    HexFind* find() { return &find_; }
    const HexFile& bytes() const { return bytes_; }
    QString sizeText() const;
    QString place() const;
    QString spoken() const;
    QString selectionText() const;
    bool isEditing() const { return editing_; }
    void setEditing(bool on);

    Column column() const { return column_; }
    void setColumn(Column column);
    std::uint64_t caret() const { return caret_; }
    bool lowDigit() const { return low_digit_; }
    // The selected bytes, from the first to the last. Without a selection it is that of the caret.
    std::pair<std::uint64_t, std::uint64_t> selected() const;
    bool hasSelection() const { return anchor_ != caret_; }
    void setCaret(std::uint64_t offset, bool select = false);
    // Goes there and shows it in the middle.
    void show(std::uint64_t offset, std::uint64_t count);
    // One letter from the keyboard, for the column that has it. False if it has no meaning.
    bool type(QChar letter);

    // Of the view, which can come and go
    std::uint64_t top = 0;

Q_SIGNALS:
    void bytesChanged();
    void caretChanged();
    void columnChanged();
    void editingChanged();
    void placeWanted();
    void told(const QString& message);

private:
    void changed();
    void copy() const;
    void reopen(bool keep_changes);

    std::filesystem::path file_;
    HexFile bytes_;
    Column column_ = Column::Hex;
    std::uint64_t anchor_ = 0;
    std::uint64_t caret_ = 0;
    bool low_digit_ = false; // the next one, of the byte at the caret
    bool typing_ = false;    // goes on with the same undo step
    bool editing_ = false;
    HexFind find_;
};

} // namespace ord
