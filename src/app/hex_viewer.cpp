// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "hex_viewer.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QLocale>
#include <QPointer>

#include <algorithm>
#include <utility>

namespace ord {

using namespace Qt::StringLiterals;

namespace {

constexpr std::uint64_t most_copied = 16'000'000;

QString hex_number(std::uint64_t value) {
    return u"0x"_s + QString::number(qulonglong{value}, 16).toUpper();
}

} // namespace

// ---------------------------------------------------------------- find

void HexFind::setText(const QString& text) {
    if (text != text_) {
        text_ = text;
        changed();
    }
}

void HexFind::setMatchCase(bool match_case) {
    if (match_case != match_case_) {
        match_case_ = match_case;
        changed();
    }
}

void HexFind::setBytes(bool bytes) {
    if (bytes != bytes_) {
        bytes_ = bytes;
        changed();
    }
}

void HexFind::openBar() {
    if (!std::exchange(open_, true)) {
        Q_EMIT openChanged();
    }
    Q_EMIT focusWanted();
}

void HexFind::close() {
    stop_.request_stop();
    if (std::exchange(open_, false)) {
        Q_EMIT openChanged();
    }
}

void HexFind::next() {
    look(viewer_->selected().first + 1, true);
}

void HexFind::previous() {
    look(viewer_->selected().first, false);
}

void HexFind::changed() {
    Q_EMIT queryChanged();
    look(viewer_->selected().first, true);
}

void HexFind::tell(const QString& status, bool failed) {
    status_ = status;
    failed_ = failed;
    Q_EMIT statusChanged();
}

void HexFind::look(std::uint64_t from, bool forward) {
    stop_.request_stop();
    stop_ = {};
    HexFile::Query query{.bytes = text_.toStdString(), .match_case = match_case_};
    if (query.bytes.empty()) {
        tell({}, false);
        return;
    }
    if (bytes_) {
        const auto parsed = parse_hex_bytes(query.bytes);
        if (!parsed) {
            tell(tr("Type bytes as FF D8"), true);
            return;
        }
        query = {.bytes = *parsed, .match_case = true};
    }
    tell(tr("Searching…"), false);
    worker_.run([self = QPointer(this), file = viewer_->bytes(), query = std::move(query), from,
                 forward, stop = stop_.get_token()] {
        const auto found = file.find(query, from, forward, stop);
        QMetaObject::invokeMethod(QCoreApplication::instance(),
                                  [self, stop, found, count = query.bytes.size()] {
                                      if (self == nullptr || stop.stop_requested()) {
                                          return;
                                      }
                                      self->tell(found ? QString() : tr("Not found"), false);
                                      if (found) {
                                          self->viewer_->show(*found, count);
                                      }
                                  });
    });
}

// ---------------------------------------------------------------- viewer

HexViewer::HexViewer(std::filesystem::path file, HexFile bytes, QObject* parent)
    : Viewer(parent), file_(std::move(file)), bytes_(std::move(bytes)), find_(this) {}

bool HexViewer::run(CommandId command) {
    switch (command) {
    case CommandId::Save:
    case CommandId::SaveAs:
        return false; // as for a text
    case CommandId::Revert:
        reopen(false);
        return true;
    case CommandId::Undo:
    case CommandId::Redo: {
        const auto place = command == CommandId::Undo ? bytes_.undo() : bytes_.redo();
        if (place) {
            changed();
            setCaret(*place);
            Q_EMIT placeWanted();
        }
        return true;
    }
    case CommandId::Copy:
        copy();
        return true;
    case CommandId::SelectAll:
        if (bytes_.size() > 0) {
            setCaret(0);
            setCaret(bytes_.size() - 1, true);
        }
        return true;
    case CommandId::Find:
        find_.openBar();
        return true;
    case CommandId::FindNext:
        find_.next();
        return true;
    case CommandId::FindPrevious:
        find_.previous();
        return true;
    case CommandId::GoToLine:
        return false; // the same field, with an offset
    case CommandId::InsertTab:
        setColumn(column_ == Column::Hex ? Column::Text : Column::Hex);
        return true;
    default:
        return Viewer::run(command);
    }
}

Picker::LineAnswer HexViewer::goToLine(QStringView text) {
    const QString last = hex_number(bytes_.size() - std::min<std::uint64_t>(bytes_.size(), 1));
    if (text.trimmed().isEmpty()) {
        return {.message = tr("Type an offset up to %1, such as 512 or 0x200").arg(last)};
    }
    const auto offset = parse_offset(text.toString().toStdString());
    if (!offset || *offset >= bytes_.size()) {
        return {.message = tr("Not an offset up to %1").arg(last), .failed = true};
    }
    setCaret(*offset);
    Q_EMIT placeWanted();
    return {.message = tr("Offset %1").arg(place())};
}

std::function<void()> HexViewer::placeKeeper() {
    return [self = QPointer(this), anchor = anchor_, caret = caret_] {
        if (self != nullptr) {
            self->setCaret(anchor);
            self->setCaret(caret, true);
            Q_EMIT self->placeWanted();
        }
    };
}

Viewer::Saver HexViewer::saver() const {
    return [bytes = bytes_](const std::filesystem::path& file,
                            const std::optional<FileStamp>& expected) {
        return bytes.save(file, expected);
    };
}

void HexViewer::saved(const std::filesystem::path& file) {
    file_ = file;
    reopen(true);
}

// The user can type while a save runs, so the bytes that differ from the new file stay changed.
void HexViewer::reopen(bool keep_changes) {
    auto now = HexFile::open(file_);
    if (!now) {
        Q_EMIT told(QString::fromLocal8Bit(now.error().message()));
        return;
    }
    if (keep_changes) {
        now->take_changes(bytes_);
    }
    bytes_ = std::move(*now);
    typing_ = false;
    changed();
    setCaret(caret_);
}

void HexViewer::checkDisk() {
    const FileStamp now = stamp_of(file_);
    if (!isModified() && now != FileStamp{} && now != bytes_.stamp()) {
        reopen(false);
    }
}

void HexViewer::changed() {
    Q_EMIT bytesChanged();
    Q_EMIT modifiedChanged();
}

QString HexViewer::sizeText() const {
    return QLocale().formattedDataSize(static_cast<qint64>(bytes_.size()), 1,
                                       QLocale::DataSizeSIFormat);
}

QString HexViewer::place() const {
    return tr("%1 (%2)").arg(hex_number(caret_), QLocale().toString(qulonglong{caret_}));
}

QString HexViewer::spoken() const {
    const std::string byte = bytes_.read(caret_, 1);
    if (byte.empty()) {
        return {};
    }
    const auto value = static_cast<unsigned char>(byte.front());
    const QString hex = QStringLiteral("%1").arg(value, 2, 16, QLatin1Char('0')).toUpper();
    return value > 0x20 && value < 0x7F
               ? tr("%1, %2, at %3")
                     .arg(hex, QString(QLatin1Char(byte.front())), hex_number(caret_))
               : tr("%1, at %2").arg(hex, hex_number(caret_));
}

QString HexViewer::selectionText() const {
    const auto [first, last] = selected();
    return hasSelection() ? tr("%1 bytes").arg(QLocale().toString(qulonglong{last - first + 1}))
                          : QString();
}

void HexViewer::setEditing(bool on) {
    if (on != editing_) {
        editing_ = on;
        low_digit_ = false;
        Q_EMIT editingChanged();
    }
}

void HexViewer::setColumn(Column column) {
    if (column != column_) {
        column_ = column;
        low_digit_ = false;
        typing_ = false;
        Q_EMIT columnChanged();
    }
}

std::pair<std::uint64_t, std::uint64_t> HexViewer::selected() const {
    return std::minmax(anchor_, caret_);
}

void HexViewer::setCaret(std::uint64_t offset, bool select) {
    caret_ = std::min(offset, bytes_.size() - std::min<std::uint64_t>(bytes_.size(), 1));
    if (!select) {
        anchor_ = caret_;
    }
    anchor_ = std::min(anchor_, bytes_.size());
    low_digit_ = false;
    typing_ = false;
    Q_EMIT caretChanged();
}

void HexViewer::show(std::uint64_t offset, std::uint64_t count) {
    setCaret(offset + count - 1);
    anchor_ = caret_;
    caret_ = offset;
    Q_EMIT caretChanged();
    Q_EMIT placeWanted();
}

bool HexViewer::type(QChar letter) {
    if (!editing_ || bytes_.size() == 0) {
        return false;
    }
    const std::uint64_t at = low_digit_ ? caret_ : selected().first;
    std::string bytes;
    bool byte_done = true;
    if (column_ == Column::Text) {
        if (!letter.isPrint()) {
            return false;
        }
        bytes = QString(letter).toStdString();
    } else {
        bool valid = false;
        const uint digit = QString(letter).toUInt(&valid, 16);
        if (!valid) {
            return false;
        }
        const std::string old = bytes_.read(at, 1);
        const uint value = old.empty() ? 0 : static_cast<unsigned char>(old[0]);
        bytes.push_back(static_cast<char>(low_digit_ ? (value & 0xF0U) | digit
                                                     : (digit << 4U) | (value & 15U)));
        byte_done = low_digit_;
    }
    bytes_.replace(at, bytes, !typing_);
    changed();
    const bool last = at + bytes.size() >= bytes_.size();
    anchor_ = caret_ = !byte_done ? at : last ? bytes_.size() - 1 : at + bytes.size();
    low_digit_ = !byte_done;
    typing_ = true;
    Q_EMIT caretChanged();
    return true;
}

void HexViewer::copy() const {
    const auto [first, last] = selected();
    if (bytes_.size() == 0) {
        return;
    }
    if (last - first >= most_copied) {
        Q_EMIT const_cast<HexViewer*>(this)->told(tr("This is too much to copy"));
        return;
    }
    const std::string bytes = bytes_.read(first, static_cast<std::size_t>(last - first + 1));
    if (column_ == Column::Hex) {
        QGuiApplication::clipboard()->setText(QString::fromStdString(hex_text(bytes)));
        return;
    }
    const QByteArrayView view(bytes.data(), static_cast<qsizetype>(bytes.size()));
    const bool is_text = view.isValidUtf8() && !view.contains('\0');
    QGuiApplication::clipboard()->setText(
        QString::fromStdString(is_text ? bytes : printable_text(bytes)));
}

} // namespace ord
