// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "keymap.h"
#include "page_preview.h"

#include <QAbstractListModel>
#include <QHash>
#include <QStringList>
#include <QVariantList>
#include <qqmlregistration.h>

#include <vector>

namespace ord {

class Settings;

// An article of the help: docs/help/*.md, which is in the program.
struct HelpArticle {
    QString id; // the name of the file, without its number
    QString section;
    QString title;
    QString text;                      // Markdown, with {save} for the key of a command
    std::vector<const Command*> runs;  // the buttons
    std::vector<const Command*> about; // all commands that it names
    QHash<QString, int> words;         // what it is found by, and how much each word counts
};

struct HelpHit {
    const HelpArticle* article = nullptr;
    int score = 0;
    bool good = false; // all words match, and some of them in an important place
};

class HelpBook {
public:
    static const HelpBook& instance(); // reads the articles at its first use

    const std::vector<HelpArticle>& articles() const { return articles_; }
    const HelpArticle* find(const QString& id) const;
    // The best ones first. All of them for an empty query. The query can also be a key such as
    // "ctrl+w". If none is good, it gives the nearest ones.
    std::vector<HelpHit> find(const QString& query, const Keymap& keymap) const;
    // Counts a search that is over, and the article that the user opened, if any. The first
    // position is 1. It shows us which articles are missing or hard to find.
    void count(const QString& query, const Keymap& keymap, const char* place,
               const HelpArticle* article, int position) const;
    // The Markdown with the keys that the user has now
    static QString textOf(const HelpArticle& article, const Keymap& keymap);

private:
    HelpBook();
    std::vector<HelpArticle> articles_;
};

// One typing mistake in a word of four letters, and two in a longer one
bool is_nearly(QStringView typed, QStringView word);

class HelpPage : public PagePreview {
    Q_OBJECT
    QML_ANONYMOUS

public:
    HelpPage() : PagePreview(Kind::Markdown, nullptr) {}
    void show(const QString& markdown);
};

// The help window: the list of the articles that the search finds, and the one that is open.
class Help : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the program")
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged FINAL)
    Q_PROPERTY(bool nearest READ onlyNearest NOTIFY queryChanged FINAL) // none is a good match
    Q_PROPERTY(int count READ count NOTIFY queryChanged FINAL)
    Q_PROPERTY(int current READ current WRITE setCurrent NOTIFY currentChanged FINAL)
    Q_PROPERTY(QString title READ title NOTIFY currentChanged FINAL)
    Q_PROPERTY(QStringList buttons READ buttons NOTIFY currentChanged FINAL)
    Q_PROPERTY(ord::PagePreview* page READ page CONSTANT FINAL)

public:
    enum Role : std::uint16_t { TitleRole = Qt::UserRole, SectionRole };

    explicit Help(Settings& settings);

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString query() const { return query_; }
    void setQuery(const QString& query);
    bool onlyNearest() const { return !query_.isEmpty() && !hits_.empty() && !hits_.front().good; }
    int count() const { return static_cast<int>(hits_.size()); }
    int current() const { return current_; }
    void setCurrent(int row);
    Q_INVOKABLE void step(bool down);
    QString title() const { return open_ != nullptr ? open_->title : QString(); }
    QStringList buttons() const;
    // The window closes. An empty query ends the search, too.
    void endSearch();
    Q_INVOKABLE void runButton(int index);
    PagePreview* page() { return &page_; }

    // An article, or the first one. The search is empty then.
    void open(const QString& id);

Q_SIGNALS:
    void queryChanged();
    void currentChanged();
    void commandWanted(ord::CommandId id);

private:
    void show(const HelpArticle* article);

    Settings& settings_;
    QString query_;
    std::vector<HelpHit> hits_;
    int current_ = -1;
    const HelpArticle* open_ = nullptr;
    HelpPage page_;
};

} // namespace ord
