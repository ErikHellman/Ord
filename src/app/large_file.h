// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/large_text.h"
#include "viewer.h"
#include "worker.h"

#include "remote_log.h"

#include <QPointer>
#include <QTimer>

namespace ord {

class LargeFile;
class RemoteLog;

// Find in a large file. It has the names of Search, so that the same bar shows it.
class LargeFind : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the file")
    Q_PROPERTY(bool open READ isOpen NOTIFY openChanged FINAL)
    Q_PROPERTY(bool replaceOpen READ replaceOpen CONSTANT FINAL)
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY queryChanged FINAL)
    Q_PROPERTY(bool matchCase READ matchCase WRITE setMatchCase NOTIFY queryChanged FINAL)
    Q_PROPERTY(bool regex READ regex WRITE setRegex NOTIFY queryChanged FINAL)
    // Only the lines with a match show.
    Q_PROPERTY(bool onlyMatches READ onlyMatches WRITE setOnlyMatches NOTIFY filterChanged FINAL)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged FINAL)
    Q_PROPERTY(bool failed READ failed NOTIFY statusChanged FINAL)

public:
    explicit LargeFind(LargeFile* file);
    ~LargeFind() override;

    bool isOpen() const { return open_; }
    static bool replaceOpen() { return false; }
    QString text() const { return QString::fromStdString(query_.text); }
    void setText(const QString& text);
    bool matchCase() const { return query_.match_case; }
    void setMatchCase(bool match_case);
    bool regex() const { return query_.regex; }
    void setRegex(bool regex);
    bool onlyMatches() const { return only_matches_; }
    void setOnlyMatches(bool only);
    // The lines are those of a search, and not all.
    bool filters() const { return open_ && only_matches_ && pattern_.has_value(); }
    QString status() const;
    bool failed() const { return !error_.isEmpty() || too_complex_; }

    void openBar(const QString& text = {});
    Q_INVOKABLE void close();
    Q_INVOKABLE void next() { step(1); }
    Q_INVOKABLE void previous() { step(-1); }

    const std::vector<Match>& matches() const { return open_ ? matches_ : nothing_; }
    const std::vector<std::uint64_t>& lines() const { return lines_; }
    std::optional<std::size_t> current() const { return current_; }
    bool busy() const { return running_; }
    void fileGrew();
    void fileIsNew();

Q_SIGNALS:
    void openChanged();
    void queryChanged();
    void filterChanged();
    void statusChanged();
    void matchesChanged();
    void matchShown(ord::Match match);
    void focusWanted();

private:
    void setQuery(SearchQuery query);
    void restart();
    void search();
    void add(LargeText::Found found);
    void step(int by);

    LargeFile* file_;
    SearchQuery query_;
    std::optional<Pattern> pattern_;
    QString error_;
    std::vector<Match> matches_;
    std::vector<Match> nothing_;
    std::vector<std::uint64_t> lines_;
    std::optional<std::size_t> current_;
    std::uint64_t searched_ = 0;
    bool more_ = false;
    bool too_complex_ = false;
    bool open_ = false;
    bool only_matches_ = false;
    bool running_ = false;
    std::uint64_t generation_ = 0;
    std::stop_source stop_;
    Worker worker_;
};

// A file that is too large for the editor, or that another program still writes. Counts its lines
// in the background, and follows it when it grows.
class LargeFile : public Viewer {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the document")
    Q_PROPERTY(ord::LargeFind* find READ find CONSTANT FINAL)
    Q_PROPERTY(QString size READ sizeText NOTIFY changed FINAL)
    // "1,234 lines", or how much is counted
    Q_PROPERTY(QString lines READ linesText NOTIFY changed FINAL)
    Q_PROPERTY(bool canEdit READ canEdit NOTIFY changed FINAL)
    // Output of a program
    Q_PROPERTY(bool stream READ isStream CONSTANT FINAL)
    Q_PROPERTY(bool live READ isLive NOTIFY changed FINAL)
    // Where the text comes from, if that is another computer
    Q_PROPERTY(ord::RemoteLog* log READ log NOTIFY changed FINAL)

public:
    // The file of a stream goes away with this object.
    LargeFile(std::filesystem::path file, std::shared_ptr<LargeText> text, bool stream,
              QObject* parent = nullptr);
    ~LargeFile() override;

    QString page() const override { return QStringLiteral("LargeFilePage.qml"); }
    bool run(CommandId command) override;
    Picker::LineAnswer goToLine(QStringView text) override;

    const std::shared_ptr<LargeText>& text() const { return text_; }
    LargeFind* find() { return &find_; }
    QString sizeText() const;
    QString linesText() const;
    bool canEdit() const;
    bool isStream() const { return stream_; }
    bool isLive() const { return live_; }
    RemoteLog* log() const;
    void setLog(RemoteLog* log);
    // Stays at the end while the file grows.
    void showEnd();
    // Goes to this line, which can need the count of the lines.
    void showLineWhenCounted(std::uint64_t line);
    // Looks at the disk now.
    void look();
    // What the view has selected, for the find bar
    void setSelected(const QString& text) { selected_ = text; }

    static QString nameOf(std::uint64_t bytes);
    double estimatedLines() const; // while the count runs

    // Of the view, which can come and go
    struct State {
        std::uint64_t top = 0;
        double hidden = 0;
        double scroll_x = 0;
        std::uint64_t anchor = 0;
        std::uint64_t caret = 0;
    };
    State state;
    bool stay_at_end = false;

Q_SIGNALS:
    void changed(); // the size or the count
    void grew();
    void isNew(); // another text, which starts at its end or its beginning
    void lineWanted(quint64 begin);
    void told(const QString& message);
    void commandWanted(ord::CommandId command);

private:
    void count();
    void showWantedLine();

    std::filesystem::path file_;
    std::shared_ptr<LargeText> text_;
    bool stream_;
    bool live_ = false; // the program still runs
    QPointer<RemoteLog> log_;
    int lock_ = -1;
    bool counting_ = false;
    bool looking_ = false;
    std::uint64_t wanted_line_ = 0;
    QString selected_;
    QTimer timer_;
    LargeFind find_;
    std::stop_source stop_;
    Worker counter_;
    Worker looker_;
};

} // namespace ord
