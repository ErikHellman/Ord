// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/git.h"
#include "core/line_diff.h"
#include "core/text_buffer.h"

#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVariantMap>
#include <QtQmlIntegration/qqmlintegration.h>

#include <memory>
#include <optional>
#include <stop_token>
#include <vector>

namespace ord {

class Document;
class Git;
class Repository;

// What git knows about the file of a document: the lines that differ from the last commit, and
// who changed each line last.
class GitFile : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the program")
    // The file is in the last commit.
    Q_PROPERTY(bool tracked READ tracked NOTIFY changesChanged FINAL)
    Q_PROPERTY(int count READ count NOTIFY changesChanged FINAL)
    Q_PROPERTY(bool blameShown READ blameShown WRITE setBlameShown NOTIFY blameChanged FINAL)

public:
    GitFile(Document* document, Git& git);
    ~GitFile() override;

    // Reads the last commit and the people again.
    void refresh();
    std::shared_ptr<Repository> repository() const { return repository_; }

    bool tracked() const { return base_.has_value(); }
    const std::vector<LineChange>& changes() const { return changes_; }
    int count() const { return static_cast<int>(changes_.size()); }
    // The change at this line, or -1. One of deleted lines belongs to the lines around it.
    int changeAt(std::size_t line) const;
    // The next one after this line, or before it. Goes on at the other end. -1 without any.
    Q_INVOKABLE int nextChange(int line, bool forward) const {
        return nextChange(static_cast<std::size_t>(line), forward);
    }
    int nextChange(std::size_t line, bool forward) const;
    // The lines before the change
    Q_INVOKABLE QString before(int change) const;
    Q_INVOKABLE int kindOf(int change) const;
    Q_INVOKABLE int firstLine(int change) const;
    Q_INVOKABLE int lastLine(int change) const; // the change is above its end
    Q_INVOKABLE void revert(int change);

    bool blameShown() const { return blame_shown_; }
    void setBlameShown(bool shown);
    // Null for a line without a commit
    const GitBlame::Commit* commitOf(std::size_t line) const;
    const GitBlame& blame() const { return blame_; }
    bool blamed() const { return !blame_.lines.empty(); }
    // For the card: author, mail, date, hash and message
    Q_INVOKABLE QVariantMap commitAt(int line);

Q_SIGNALS:
    void changesChanged();
    void blameChanged();
    // The whole message of a commit is here.
    void messageRead();
    void repositoryChanged();

private:
    void fileChanged();
    void edited(const Text& old, const Change& change);
    void compare();
    void readBlame();
    template <typename Then>
    void ask(std::vector<std::string> arguments, std::string input, const Then& then);

    Document* document_;
    Git& git_;
    std::shared_ptr<Repository> repository_;
    std::optional<Text> base_; // of the last commit
    std::vector<LineChange> changes_;
    bool comparing_ = false;
    bool compare_again_ = false;

    bool blame_shown_ = false;
    GitBlame blame_;
    std::map<std::string, QString> messages_;
    bool started_ = false;
    QTimer typing_;
    std::stop_source stop_;
};

} // namespace ord
