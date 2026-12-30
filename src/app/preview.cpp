// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "preview.h"

#include "document.h"
#include "drawing_preview.h"
#include "page_preview.h"
#include "table_preview.h"

namespace ord {

namespace {
constexpr int pause_ms = 150; // after the last key
constexpr std::size_t largest_text = 50'000'000;
constexpr std::size_t searched_for_drawing = 2000;
} // namespace

Preview::Kind Preview::kindOf(const Document& document) {
    if (document.text().size() >= largest_text) {
        return Kind::None;
    }
    const std::string_view language = document.language().id;
    if (language == "xml") {
        const std::string first = document.text().substr(0, searched_for_drawing);
        return first.contains("<svg") || document.file().extension() == ".svg" ? Kind::Picture
                                                                               : Kind::None;
    }
    if (language == "csv") {
        return Kind::Table;
    }
    if (language == "markdown") {
        return Kind::Markdown;
    }
    if (language == "calendar") {
        return Kind::Calendar;
    }
    if (language == "mail") {
        return Kind::Mail;
    }
    if (language == "rtf") {
        return Kind::RichText;
    }
    return Kind::None;
}

Preview* Preview::make(Kind kind, Document* document) {
    switch (kind) {
    case Kind::Picture:
        return new DrawingPreview(document);
    case Kind::Table:
        return new TablePreview(document);
    case Kind::Markdown:
    case Kind::Calendar:
    case Kind::Mail:
    case Kind::RichText:
        return new PagePreview(kind, document);
    default:
        return nullptr;
    }
}

Preview::Preview(Document* document) : Viewer(document), document_(document) {
    timer_.setSingleShot(true);
    timer_.setInterval(pause_ms);
    connect(&timer_, &QTimer::timeout, this, &Preview::renderNow);
    if (document == nullptr) { // a page of the help
        return;
    }
    connect(document, &Document::edited, this, [this] {
        current_ = false;
        if (active_) {
            timer_.start();
        }
    });
}

Preview::~Preview() {
    ++*newest_; // what still runs stops
}

bool Preview::run(CommandId /*command*/) {
    return false;
}

void Preview::setActive(bool active) {
    active_ = active;
    if (active && !current_) {
        renderNow();
    }
}

void Preview::renderNow() {
    timer_.stop();
    current_ = true;
    if (document_ == nullptr) {
        return;
    }
    render(document_->text());
}

} // namespace ord
