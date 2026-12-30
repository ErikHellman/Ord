// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <QAbstractListModel>
#include <QStringList>
#include <QtQmlIntegration/qqmlintegration.h>

#include <functional>
#include <optional>
#include <vector>

namespace ord {

// One field that finds commands, tabs and files, languages, or keys by their name.
class Picker : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the window")
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY textChanged FINAL)
    Q_PROPERTY(QString symbol READ symbol CONSTANT FINAL)
    Q_PROPERTY(QString hint READ hint NOTIFY hintChanged FINAL)
    // The row that Return runs, or -1.
    Q_PROPERTY(int current READ current WRITE setCurrent NOTIFY currentChanged FINAL)
    Q_PROPERTY(int count READ count NOTIFY countChanged FINAL)
    // In place of the rows, for example "Go to line 42"
    Q_PROPERTY(QString message READ message NOTIFY messageChanged FINAL)
    Q_PROPERTY(bool failed READ failed NOTIFY messageChanged FINAL)
    // Files open beside the current one, also without the Alt key.
    Q_PROPERTY(bool aside READ aside NOTIFY asideChanged FINAL)
    // The rows have headings, and there is more room for them.
    Q_PROPERTY(bool sections READ sections CONSTANT FINAL)

public:
    enum Role : std::uint16_t {
        TitleRole = Qt::UserRole,
        DetailRole,
        KeysRole,
        CheckedRole,
        SectionRole
    };
    enum class Mode : std::uint8_t { Everything, Languages, Shortcuts, Remote };

    struct Entry {
        QString title;
        QString detail;
        QStringList keys; // the caps of one key combination
        QString section;
        QStringList names; // that find it as well, if they are complete
        bool checked = false;
        bool document = false;   // a tab or a file, which comes before a command
        bool only_found = false; // not in the list without a text
        std::function<void()> run;
        std::function<void()> run_aside; // on the other side of a split window
        std::function<void()> preview;   // while it is selected with the arrows
        bool article = false;            // of the help, for this text
        bool stays = false;              // The picker stays open, and shows other entries.
    };

    Picker(Mode mode, QString hint, std::vector<Entry> entries, QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    Mode mode() const { return mode_; }
    QString text() const { return text_; }
    void setText(const QString& text);
    QString hint() const { return hint_; }
    int current() const { return current_; }
    void setCurrent(int row);
    int count() const { return static_cast<int>(rows_.size()); }
    QString message() const { return message_; }
    bool failed() const { return failed_; }
    bool aside() const { return aside_; }
    void setAside(bool aside) {
        aside_ = aside;
        Q_EMIT asideChanged();
    }
    bool sections() const { return mode_ == Mode::Shortcuts; }

    // Shows other entries, with an empty field. A message shows in their place until then.
    void setEntries(const QString& hint, std::vector<Entry> entries);
    void setMessage(const QString& message, bool failed);
    // New entries are on their way, so nothing can be chosen.
    void wait(bool waits) { waits_ = waits; }
    bool waits() const { return waits_; }
    QString symbol() const { return mode_ == Mode::Remote ? QStringLiteral("network") : QString(); }
    // An entry that the text itself makes, which comes first
    std::function<std::optional<Entry>(const QString& text)> typed;

    // Finds articles of the help. With `only`, because the text starts with '?', all of them,
    // and otherwise a few good ones, which come last.
    std::function<std::vector<Entry>(const QString& query, bool only)> articles;

    // The user closed it with this text, without a choice.
    std::function<void(const QString& text)> left;

    // Replaces the entries that are `only_found`.
    void setFound(std::vector<Entry> entries);

    // A text that starts with ':' goes to a line. Gives what to show, and if it is wrong.
    struct LineAnswer {
        QString message;
        bool failed = false;
    };
    std::function<LineAnswer(QStringView text)> goToLine;
    // Takes back what previews and goToLine changed.
    std::function<void()> restore;

    Q_INVOKABLE void step(bool down);
    // Runs this row, or keeps the line.
    Q_INVOKABLE void choose(int row, bool aside = false);
    Q_INVOKABLE void cancel();

Q_SIGNALS:
    void textChanged();
    void currentChanged();
    void countChanged();
    void messageChanged();
    void hintChanged();
    void asideChanged();
    void closed();

private:
    struct Row {
        std::size_t entry;
        int score = 0;
    };
    void find();
    QString marked(const Entry& entry, bool detail) const; // HTML

    Mode mode_;
    QString hint_;
    std::vector<Entry> entries_;
    std::vector<Row> rows_;
    QString found_; // the query of rows_
    QString text_;
    QString message_;
    bool failed_ = false;
    bool changed_ = false; // by a preview or goToLine
    bool waits_ = false;
    bool has_typed_ = false; // The first entry is from `typed`.
    int current_ = -1;
    bool aside_ = false;
};

} // namespace ord
