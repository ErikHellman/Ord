// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/search.h"
#include "document.h"
#include "worker.h"

#include <QObject>
#include <QPointer>
#include <QTimer>
#include <qqmlregistration.h>

#include <cstdint>
#include <optional>
#include <stop_token>

namespace ord {

// Find and replace in one document, and the state of its find bar. Searches in the background,
// on a snapshot of the text.
class Search : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the window")
    Q_PROPERTY(bool open READ isOpen NOTIFY openChanged FINAL)
    Q_PROPERTY(bool replaceOpen READ isReplaceOpen WRITE setReplaceOpen NOTIFY openChanged FINAL)
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY queryChanged FINAL)
    Q_PROPERTY(bool matchCase READ matchCase WRITE setMatchCase NOTIFY queryChanged FINAL)
    Q_PROPERTY(bool regex READ regex WRITE setRegex NOTIFY queryChanged FINAL)
    Q_PROPERTY(
        QString replacement READ replacement WRITE setReplacement NOTIFY replacementChanged FINAL)
    // "3 of 12", or why there is nothing.
    Q_PROPERTY(QString status READ status NOTIFY statusChanged FINAL)
    Q_PROPERTY(bool failed READ failed NOTIFY statusChanged FINAL)

public:
    explicit Search(Document* document);
    ~Search() override;

    bool isOpen() const { return open_; }
    bool isReplaceOpen() const { return replace_open_; }
    void setReplaceOpen(bool open);
    QString text() const { return QString::fromStdString(query_.text); }
    void setText(const QString& text);
    bool matchCase() const { return query_.match_case; }
    void setMatchCase(bool match_case);
    bool regex() const { return query_.regex; }
    void setRegex(bool regex);
    QString replacement() const { return QString::fromStdString(replacement_); }
    void setReplacement(const QString& replacement);
    QString status() const;
    bool failed() const;

    // Opens the bar, with the selected text if it is a part of one line.
    void openBar(bool replace);
    // Goes on with the bar of another document, without the keyboard.
    void continueFrom(const Search& other);
    Q_INVOKABLE void close();
    Q_INVOKABLE void next() { step(Action::Next); }
    Q_INVOKABLE void previous() { step(Action::Previous); }
    // Replaces the current match and goes to the next one.
    Q_INVOKABLE void replace() { step(Action::Replace); }
    Q_INVOKABLE void replaceAll();
    // Makes the selected text the search text, without the bar.
    void useSelection();

    // The matches that the view marks. Empty while the bar is closed.
    const std::vector<Match>& matches() const { return open_ ? matches_.list : nothing_; }
    std::optional<std::size_t> current() const { return current_; }
    bool busy() const { return running_ || replacing_ || delay_.isActive(); }

Q_SIGNALS:
    void openChanged();
    void queryChanged();
    void replacementChanged();
    void statusChanged();
    void matchesChanged();
    // The view shows this match. It also selects it while the bar is closed.
    void matchShown(ord::Match match, bool select);
    // The keyboard goes to the bar.
    void focusWanted();

private:
    enum class Action : std::uint8_t { None, Next, Previous, Replace };

    void setQuery(SearchQuery query);
    void compile();
    void start();
    void finished(Matches matches);
    void step(Action action);
    void replaceCurrent();
    void applyAll(const Text& before, const std::optional<Replacements>& result);
    void showMatch(std::size_t index);
    void documentEdited(const Text& old, const Change& change);
    Selection selection() const;
    std::string selectedText() const;
    template <typename Work, typename Then>
    void inBackground(Work work, Then then);

    Document* document_;
    SearchQuery query_;
    std::string replacement_;
    std::optional<Pattern> pattern_; // nothing without a text or with an error
    std::string error_;
    QString message_; // after Replace All, until the next change

    Matches matches_;
    std::vector<Match> nothing_;
    std::optional<std::size_t> current_;
    Selection seen_;         // the selection when the current match was shown
    std::size_t origin_ = 0; // the first match at or after this place becomes the current one
    bool jump_ = false;      // to it, when the search is ready
    bool fresh_ = false;     // the matches are those of the text now
    bool running_ = false;
    bool replacing_ = false;
    Action pending_ = Action::None;

    bool open_ = false;
    bool replace_open_ = false;
    QTimer delay_; // after an edit
    std::stop_source stop_;
    Worker worker_;
};

} // namespace ord
