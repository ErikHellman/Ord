// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "page_preview.h"

#include "core/calendar.h"
#include "core/mail.h"
#include "core/markdown.h"
#include "core/remote_path.h"
#include "core/rtf.h"
#include "count_use.h"
#include "desktop_actions.h"
#include "document.h"

#include <QDate>
#include <QLocale>
#include <QTime>
#include <QTimeZone>

#include <algorithm>
#include <map>
#include <utility>

namespace ord {

namespace {

// Days and times as the user has them
DayWords day_words() {
    const QLocale locale;
    return {.day =
                [locale](std::chrono::local_days day) {
                    const QDate date =
                        QDate::fromStdSysDays(std::chrono::sys_days(day.time_since_epoch()));
                    return locale.toString(date, QLocale::LongFormat).toStdString();
                },
            .time =
                [locale](std::chrono::minutes time) {
                    return locale
                        .toString(QTime(0, 0).addSecs(static_cast<int>(time.count()) * 60),
                                  QLocale::ShortFormat)
                        .toStdString();
                },
            .zone = find_zone(QTimeZone::systemTimeZoneId().toStdString())};
}

struct Rendered {
    Page page;
    std::map<QString, QByteArray> pictures;
};

} // namespace

PagePreview::PagePreview(Kind kind, Document* document) : Preview(document), kind_(kind) {
    connect(&pictures_, &PagePictures::blocked, this, [this] {
        if (!blocked_) {
            blocked_ = true;
            Q_EMIT changed();
        }
    });
}

QString PagePreview::kindName() const {
    switch (kind_) {
    case Kind::Calendar:
        return tr("Calendar");
    case Kind::Mail:
        return tr("Mail");
    case Kind::RichText:
        return QStringLiteral("RTF");
    default:
        return QStringLiteral("Markdown");
    }
}

bool PagePreview::run(CommandId command) {
    switch (command) {
    case CommandId::Copy:
        Q_EMIT copyWanted();
        return true;
    case CommandId::SelectAll:
        Q_EMIT allWanted();
        return true;
    default:
        return Preview::run(command);
    }
}

QVariantList PagePreview::choices(const QString& /*menu*/) const {
    QVariantList all;
    const auto add = [&all](const QString& label) {
        all.push_back(
            QVariantMap{{QStringLiteral("label"), label}, {QStringLiteral("checked"), false}});
    };
    add(tr("Copy"));
    add(tr("Select All"));
    if (!menu_link_.isEmpty()) {
        add(tr("Copy Link"));
    }
    return all;
}

void PagePreview::choose(const QString& /*menu*/, int index) {
    if (index == 0) {
        Q_EMIT copyWanted();
    } else if (index == 1) {
        Q_EMIT allWanted();
    } else {
        copy_text(menu_link_);
    }
}

void PagePreview::render(const Text& text) {
    if (kind_ == Kind::Markdown) {
        pictures_.setFolder(document()->file().parent_path());
    }
    inBackground(
        [text, kind = kind_](const std::function<bool()>& /*stopped*/) {
            Rendered result;
            const std::string all = text.str();
            switch (kind) {
            case Kind::Markdown:
                result.page = read_markdown(all);
                break;
            case Kind::Calendar:
                result.page = read_calendar(all, day_words());
                break;
            case Kind::RichText:
                result.page = read_rtf(all);
                break;
            case Kind::Mail: {
                Mail mail = read_mail(all, day_words());
                result.page = std::move(mail.page);
                for (const auto& [name, bytes] : mail.pictures) {
                    result.pictures[QString::fromStdString(name)] =
                        QByteArray::fromStdString(bytes);
                }
                break;
            }
            default:
                break;
            }
            return result;
        },
        [this](Rendered&& result) {
            Page& page = result.page;
            pictures_.setEmbedded(std::move(result.pictures));
            // Ticks stay while the tasks are the same.
            const auto same = [&] {
                return content_ != nullptr &&
                       std::ranges::equal(content_->containers, page.containers,
                                          [](const PageContainer& a, const PageContainer& b) {
                                              return a.kind == b.kind && a.task == b.task;
                                          });
            };
            if (!ticked_.empty() && !same()) {
                ticked_.clear();
            }
            const bool diagram = std::ranges::any_of(
                page.blocks, [](const PageBlock& block) { return block.language == "mermaid"; });
            if (kind_ == Kind::Markdown && diagram && !is_remote(document()->file()) &&
                !std::exchange(counted_diagram_, true)) {
                count_use("markdown_mermaid");
            }
            content_ = std::make_shared<const Page>(std::move(page));
            Q_EMIT contentChanged();
            Q_EMIT changed();
        });
}

void PagePreview::showPage(Page page, std::map<QString, QByteArray> pictures) {
    pictures_.setEmbedded(std::move(pictures));
    setTopLine(0);
    content_ = std::make_shared<const Page>(std::move(page));
    Q_EMIT contentChanged();
    Q_EMIT changed();
}

void PagePreview::setRemotePictures(int choice) {
    if (choice != remote_pictures_) {
        remote_pictures_ = choice;
        pictures_.allow(choice == 2);
        Q_EMIT changed();
    }
}

bool PagePreview::asksForPictures() const {
    return remote_pictures_ == 0 && blocked_ && !asked_;
}

void PagePreview::showPictures() {
    asked_ = true;
    pictures_.allow(true);
    Q_EMIT changed();
}

void PagePreview::forgetPictures() {
    asked_ = true;
    Q_EMIT changed();
}

void PagePreview::tick(std::int32_t container) {
    if (!ticked_.erase(container)) {
        ticked_.insert(container);
    }
}

} // namespace ord
