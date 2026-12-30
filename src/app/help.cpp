// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "help.h"

#include "core/markdown.h"
#include "count_use.h"
#include "settings.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QKeySequence>
#include <QRegularExpression>

#include <algorithm>
#include <array>
#include <map>
#include <numeric>
#include <utility>

namespace ord {

using namespace Qt::StringLiterals;

namespace {

// How much a word counts, by its place
constexpr int in_title = 12;
constexpr int in_words = 8;
constexpr int in_text = 2;
// A word that matches in this place says what the article is about.
constexpr int important = 4;

constexpr std::array ignored{"a",  "an",  "and", "at",   "can",  "do",    "does", "for", "how",
                             "i",  "in",  "is",  "it",   "me",   "my",    "of",   "on",  "or",
                             "so", "the", "to",  "what", "when", "where", "with", "ord"};

QString fold(const QString& text) {
    QString folded;
    for (const QChar each : text.normalized(QString::NormalizationForm_KD)) {
        if (each.category() != QChar::Mark_NonSpacing) {
            folded += each.toLower();
        }
    }
    return folded;
}

QStringList words_of(const QString& text) {
    static const QRegularExpression between(u"[^\\p{L}\\p{N}]+"_s);
    return fold(text).split(between, Qt::SkipEmptyParts);
}

const Command* command_named(QStringView name) {
    const auto all = commands();
    const auto found = std::ranges::find_if(
        all, [&](const Command& command) { return name == QLatin1StringView(command.name); });
    return found != all.end() ? &*found : nullptr;
}

// Calls `each(command, begin, length)` for each {name}.
template <typename Each>
void for_commands(const QString& text, Each each) {
    static const QRegularExpression mark(u"\\{([a-z-]+)\\}"_s);
    for (const QRegularExpressionMatch& match : mark.globalMatch(text)) {
        if (const Command* const command = command_named(match.capturedView(1))) {
            each(*command, match.capturedStart(), match.capturedLength());
        }
    }
}

QString key_text(const Command& command, const Keymap& keymap) {
    const QList<int> keys = keymap.keys(command);
    return keys.isEmpty() ? QString() : key_caps(keys.front()).join(u'+');
}

HelpArticle read_article(const QString& name) {
    HelpArticle article;
    article.id = name.section(u'-', 1).chopped(3);
    QFile file(u":/help/"_s + name);
    if (!file.open(QIODevice::ReadOnly)) {
        return article;
    }
    const QString all = QString::fromUtf8(file.readAll());
    const qsizetype head = all.indexOf("\n\n"_L1);
    article.text = all.mid(head + 2);
    QString words;
    for (const QString& line : all.left(head).split(u'\n')) {
        const QString value = line.section(u": "_s, 1);
        if (line.startsWith("section"_L1)) {
            article.section = value;
        } else if (line.startsWith("words"_L1)) {
            words = value;
        } else if (line.startsWith("run"_L1)) {
            for (const QString& each : value.split(u", "_s)) {
                if (const Command* const command = command_named(each)) {
                    article.runs.push_back(command);
                }
            }
        }
    }
    article.title = article.text.section(u'\n', 0, 0).sliced(2);
    article.about = article.runs;
    for_commands(article.text, [&](const Command& command, qsizetype, qsizetype) {
        if (!std::ranges::contains(article.about, &command)) {
            article.about.push_back(&command);
        }
    });
    const auto add = [&](const QString& text, int weight) {
        for (const QString& word : words_of(text)) {
            int& now = article.words[word];
            now = std::max(now, weight);
        }
    };
    add(article.text, in_text);
    add(words, in_words);
    add(article.title, in_title);
    for (const Command* command : article.about) {
        add(QCoreApplication::translate("Command", command->title), in_text);
    }
    return article;
}

// Of one word of the query
int best(const HelpArticle& article, const QString& typed) {
    int score = 0;
    for (const auto& [word, weight] : article.words.asKeyValueRange()) {
        const int most = weight * 10;
        if (most <= score) {
            continue;
        }
        if (word == typed) {
            score = most;
        } else if (typed.size() > 1 && word.startsWith(typed)) {
            score = std::max(score, most * 8 / 10);
        } else if (is_nearly(typed, word)) {
            score = std::max(score, most * 6 / 10);
        }
    }
    return score;
}

bool is_key(const QString& query) {
    static const QRegularExpression key(u"^([a-z]+ ?\\+ ?)+\\S+$|^f[0-9]{1,2}$"_s);
    return key.match(query.toLower()).hasMatch();
}

// The same for "Ctrl + w", "control+W" and "cmd+w"
QString plain_key(const QString& key) {
    QStringList parts = key.toLower().remove(u' ').split(u'+');
    for (QString& part : parts) {
        part = part == "cmd"_L1 || part == "control"_L1 || part == "strg"_L1 ? u"ctrl"_s
               : part == "option"_L1                                         ? u"alt"_s
                                                                             : part;
    }
    std::ranges::sort(parts);
    return parts.join(u'+');
}

} // namespace

bool is_nearly(QStringView typed, QStringView word) {
    if (typed.size() < 4 || std::abs(typed.size() - word.size()) > 2) {
        return false;
    }
    const int allowed = typed.size() < 7 ? 1 : 2;
    // The usual distance, where two letters that changed places count as one mistake
    std::vector<int> before(static_cast<std::size_t>(word.size()) + 1);
    std::vector<int> last(before.size());
    std::vector<int> now(before.size());
    std::ranges::iota(last, 0);
    for (qsizetype i = 1; i <= typed.size(); ++i) {
        now[0] = static_cast<int>(i);
        for (qsizetype j = 1; j <= word.size(); ++j) {
            const auto at = static_cast<std::size_t>(j);
            const int other = typed[i - 1] == word[j - 1] ? 0 : 1;
            now[at] = std::min({last[at] + 1, now[at - 1] + 1, last[at - 1] + other});
            if (i > 1 && j > 1 && typed[i - 1] == word[j - 2] && typed[i - 2] == word[j - 1]) {
                now[at] = std::min(now[at], before[at - 2] + 1);
            }
        }
        std::swap(before, last);
        std::swap(last, now);
    }
    return last.back() <= allowed;
}

// ---------------------------------------------------------------- articles

HelpBook::HelpBook() {
    for (const QString& name : QDir(u":/help"_s).entryList({u"*.md"_s}, QDir::Files, QDir::Name)) {
        articles_.push_back(read_article(name));
    }
}

const HelpBook& HelpBook::instance() {
    static const HelpBook book;
    return book;
}

const HelpArticle* HelpBook::find(const QString& id) const {
    const auto found = std::ranges::find(articles_, id, &HelpArticle::id);
    return found != articles_.end() ? &*found : nullptr;
}

std::vector<HelpHit> HelpBook::find(const QString& query, const Keymap& keymap) const {
    std::vector<HelpHit> hits;
    const QString trimmed = query.trimmed();
    if (is_key(trimmed)) {
        const QString key = plain_key(trimmed);
        for (const HelpArticle& article : articles_) {
            for (const Command* command : article.about) {
                const QList<int> keys = keymap.keys(*command);
                if (std::ranges::any_of(keys, [&](int each) {
                        return plain_key(QKeySequence(each).toString()) == key;
                    })) {
                    // The article with the fewest other commands is the one about this key.
                    hits.push_back({.article = &article,
                                    .score = -static_cast<int>(article.about.size()),
                                    .good = true});
                    break;
                }
            }
        }
        std::ranges::stable_sort(hits, std::greater(), &HelpHit::score);
        if (!hits.empty()) {
            return hits;
        }
    }
    QStringList words = words_of(trimmed);
    const QStringList all = words;
    words.removeIf([](const QString& word) {
        return std::ranges::any_of(
            ignored, [&](const char* each) { return word == QLatin1StringView(each); });
    });
    if (words.isEmpty()) {
        words = all;
    }
    for (const HelpArticle& article : articles_) {
        int score = 0;
        qsizetype matches = 0;
        bool about = words.isEmpty();
        for (const QString& word : words) {
            const int one = best(article, word);
            score += one;
            matches += one > 0 ? 1 : 0;
            about = about || one >= important * 10;
        }
        if (words.isEmpty() || score > 0) {
            hits.push_back(
                {.article = &article, .score = score, .good = about && matches == words.size()});
        }
    }
    std::ranges::stable_sort(hits, [](const HelpHit& a, const HelpHit& b) {
        return std::pair(a.good, a.score) > std::pair(b.good, b.score);
    });
    if (words.isEmpty()) {
        return hits;
    }
    // What matches much less than the first one is only noise.
    if (!hits.empty()) {
        const HelpHit first = hits.front();
        std::erase_if(hits, [&](const HelpHit& hit) {
            return hit.good != first.good || hit.score * 4 < first.score;
        });
    } else {
        for (const HelpArticle& article : articles_) {
            hits.push_back({.article = &article, .score = 0, .good = false});
        }
    }
    constexpr std::size_t nearest = 5;
    if (!hits.front().good && hits.size() > nearest) {
        hits.resize(nearest);
    }
    return hits;
}

void HelpBook::count(const QString& query, const Keymap& keymap, const char* place,
                     const HelpArticle* article, int position) const {
    const std::string typed = query.trimmed().toStdString();
    if (typed.empty()) {
        return;
    }
    UsageValues values{{"query", typed},
                       {"results", static_cast<int>(std::ranges::count(find(query, keymap), true,
                                                                       &HelpHit::good))},
                       {"place", place}};
    if (article != nullptr) {
        values.emplace_back("article", article->id.toStdString());
        values.emplace_back("position", position);
    }
    count_use("help_search", values);
}

QString HelpBook::textOf(const HelpArticle& article, const Keymap& keymap) {
    QString text;
    qsizetype from = 0;
    for_commands(article.text, [&](const Command& command, qsizetype begin, qsizetype length) {
        text += QStringView(article.text).sliced(from, begin - from);
        const QString key = key_text(command, keymap);
        text += key.isEmpty() ? u'“' + QCoreApplication::translate("Command", command.title) + u'”'
                              : u'`' + key + u'`';
        from = begin + length;
    });
    return text + QStringView(article.text).sliced(from);
}

// ---------------------------------------------------------------- window

void HelpPage::show(const QString& markdown) {
    Page page = read_markdown(markdown.toStdString());
    std::map<QString, QByteArray> pictures;
    for (const PageImage& image : page.images) {
        const QString source = QString::fromStdString(image.source);
        QFile file(u":/help/"_s + source.mid(4)); // after "cid:"
        if (source.startsWith("cid:"_L1) && file.open(QIODevice::ReadOnly)) {
            pictures[source.mid(4)] = file.readAll();
        }
    }
    showPage(std::move(page), std::move(pictures));
}

Help::Help(Settings& settings)
    : settings_(settings), hits_(HelpBook::instance().find(QString(), settings.keymap())) {
    connect(&settings, &Settings::changed, this, [this] {
        if (open_ != nullptr) { // The keys can be other ones.
            page_.show(HelpBook::textOf(*open_, settings_.keymap()));
        }
    });
}

int Help::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : count();
}

QVariant Help::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= count()) {
        return {};
    }
    const HelpArticle& article = *hits_[static_cast<std::size_t>(index.row())].article;
    switch (role) {
    case Qt::DisplayRole:
    case TitleRole:
        return article.title;
    case SectionRole:
        return query_.isEmpty() ? article.section : QString();
    default:
        return {};
    }
}

QHash<int, QByteArray> Help::roleNames() const {
    return {{TitleRole, "title"_ba}, {SectionRole, "section"_ba}};
}

void Help::setQuery(const QString& query) {
    if (query == query_) {
        return;
    }
    if (query.trimmed().isEmpty()) {
        endSearch();
    }
    beginResetModel();
    query_ = query;
    hits_ = HelpBook::instance().find(query_.trimmed(), settings_.keymap());
    endResetModel();
    current_ = -1;
    if (!query_.trimmed().isEmpty() && !hits_.empty()) {
        setCurrent(0);
    } else {
        const auto found = std::ranges::find(hits_, open_, &HelpHit::article);
        current_ = found != hits_.end() ? static_cast<int>(found - hits_.begin()) : -1;
        Q_EMIT currentChanged();
    }
    Q_EMIT queryChanged();
}

void Help::setCurrent(int row) {
    if (row != current_ && row >= 0 && row < count()) {
        current_ = row;
        show(hits_[static_cast<std::size_t>(row)].article);
    }
}

void Help::step(bool down) {
    if (count() > 0) {
        setCurrent(std::clamp(current_ + (down ? 1 : -1), 0, count() - 1));
    }
}

void Help::show(const HelpArticle* article) {
    if (article != open_) {
        open_ = article;
        page_.show(HelpBook::textOf(*article, settings_.keymap()));
    }
    Q_EMIT currentChanged();
}

QStringList Help::buttons() const {
    QStringList all;
    for (const Command* command : open_ != nullptr ? open_->runs : std::vector<const Command*>()) {
        all.append(QCoreApplication::translate("Command", command->title));
    }
    return all;
}

void Help::endSearch() {
    HelpBook::instance().count(query_, settings_.keymap(), "window",
                               current_ >= 0 ? open_ : nullptr, current_ + 1);
}

void Help::runButton(int index) {
    if (open_ != nullptr && index >= 0 && std::cmp_less(index, open_->runs.size())) {
        Q_EMIT commandWanted(open_->runs[static_cast<std::size_t>(index)]->id);
    }
}

void Help::open(const QString& id) {
    setQuery({});
    const HelpArticle* const article = HelpBook::instance().find(id);
    const auto found = std::ranges::find(hits_, article, &HelpHit::article);
    if (found != hits_.end()) {
        setCurrent(static_cast<int>(found - hits_.begin()));
    } else if (open_ == nullptr) {
        setCurrent(0);
    }
}

} // namespace ord
