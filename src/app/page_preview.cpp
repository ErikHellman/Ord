// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "page_preview.h"

#include "core/markdown.h"
#include "document.h"

#include <algorithm>
#include <utility>

namespace ord {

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

void PagePreview::render(const Text& text) {
    pictures_.setFolder(document()->file().parent_path());
    inBackground(
        [text, kind = kind_](const std::function<bool()>& /*stopped*/) {
            Page page;
            switch (kind) {
            case Kind::Markdown:
                page = read_markdown(text.str());
                break;
            default:
                break;
            }
            return page;
        },
        [this](Page&& page) {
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
            content_ = std::make_shared<const Page>(std::move(page));
            Q_EMIT contentChanged();
            Q_EMIT changed();
        });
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
