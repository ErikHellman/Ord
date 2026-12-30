// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/text.h"
#include "viewer.h"
#include "worker.h"

#include <QCoreApplication>
#include <QPointer>
#include <QTimer>
#include <QVariant>

#include <atomic>
#include <functional>
#include <memory>
#include <type_traits>

namespace ord {

class Document;

// Shows a text as a person reads it, such as a table for a CSV file. It follows the text and never
// changes it.
class Preview : public Viewer {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the document")
    // The text and this scroll together, if they are beside each other.
    Q_PROPERTY(bool syncs READ syncs CONSTANT FINAL)
    Q_PROPERTY(double topLine READ topLine CONSTANT FINAL)
    // The keyboard is in it.
    Q_PROPERTY(bool focused MEMBER focused_ NOTIFY focusedChanged FINAL)

public:
    enum class Kind : std::uint8_t { None, Picture, Table, Markdown, Calendar, Mail, RichText };
    static Kind kindOf(const Document& document);
    static Preview* make(Kind kind, Document* document);

    explicit Preview(Document* document);
    ~Preview() override;

    // The others go to the text.
    bool run(CommandId command) override;
    virtual bool syncs() const { return false; }
    // For menus whose name begins with "preview-"
    virtual QVariantList choices(const QString& /*menu*/) const { return {}; }
    virtual void choose(const QString& /*menu*/, int /*index*/) {}
    bool isFocused() const { return focused_; }
    // Only while it shows it follows the text.
    void setActive(bool active);

    // The line of the text at the top, and the part of it that is hidden
    double topLine() const { return top_line_; }
    void setTopLine(double line) { top_line_ = line; }
    Q_INVOKABLE void showLine(double line) {
        top_line_ = line;
        Q_EMIT lineWanted(line);
    }

Q_SIGNALS:
    void focusedChanged();
    void lineWanted(double line);

protected:
    Document* document() const { return document_; }
    // Makes the content again, usually with inBackground().
    virtual void render(const Text& text) = 0;
    void renderNow();

    // Runs `work(stopped)` on another thread and `then(result)` here, if there is nothing newer.
    template <typename Work, typename Then>
    void inBackground(Work work, Then then) {
        const std::uint64_t mine = ++*newest_;
        worker_.run([self = QPointer<Preview>(this), newest = newest_, mine, work = std::move(work),
                     then = std::move(then)] mutable {
            const std::function<bool()> stopped = [newest, mine] { return *newest != mine; };
            if (stopped()) {
                return;
            }
            auto result =
                std::make_shared<std::invoke_result_t<Work, std::function<bool()>>>(work(stopped));
            QMetaObject::invokeMethod(QCoreApplication::instance(),
                                      [self, newest, mine, result, then = std::move(then)] mutable {
                                          if (self != nullptr && *newest == mine) {
                                              then(std::move(*result));
                                          }
                                      });
        });
    }

private:
    Document* document_;
    QTimer timer_;
    bool active_ = false;
    bool current_ = false; // shows the text as it is now
    bool focused_ = false;
    double top_line_ = 0;
    std::shared_ptr<std::atomic<std::uint64_t>> newest_ =
        std::make_shared<std::atomic<std::uint64_t>>(0);
    Worker worker_;
};

} // namespace ord
