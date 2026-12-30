// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/page.h"
#include "page_pictures.h"
#include "preview.h"

#include <memory>
#include <set>

namespace ord {

// A Markdown text, a calendar, a mail or an RTF text as a page
class PagePreview : public Preview {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the document")
    Q_PROPERTY(bool ready READ isReady NOTIFY changed FINAL)
    // Pictures from elsewhere: 0 asks, 1 never, 2 always
    Q_PROPERTY(int remotePictures READ remotePictures WRITE setRemotePictures NOTIFY changed FINAL)
    Q_PROPERTY(bool asksForPictures READ asksForPictures NOTIFY changed FINAL)
    Q_PROPERTY(QString kindName READ kindName CONSTANT FINAL)

public:
    PagePreview(Kind kind, Document* document);

    QString page() const override { return QStringLiteral("ReaderPage.qml"); }
    bool run(CommandId command) override;
    // "preview-page" is the menu of the right button.
    QVariantList choices(const QString& menu) const override;
    void choose(const QString& menu, int index) override;
    bool syncs() const override { return kind_ == Kind::Markdown; }

    bool isReady() const { return content_ != nullptr; }
    const std::shared_ptr<const Page>& content() const { return content_; }
    PagePictures& pictures() { return pictures_; }
    QString kindName() const;
    int remotePictures() const { return remote_pictures_; }
    void setRemotePictures(int choice);
    bool asksForPictures() const;
    Q_INVOKABLE void setMenuLink(const QString& link) { menu_link_ = link; }
    Q_INVOKABLE void showPictures();
    Q_INVOKABLE void forgetPictures(); // the notice goes

    // Tasks whose box shows the opposite of the text. It never changes the file.
    const std::set<std::int32_t>& ticked() const { return ticked_; }
    void tick(std::int32_t container);

Q_SIGNALS:
    void changed();
    void contentChanged();
    void copyWanted();
    void allWanted();

protected:
    // For a page that is not from a document
    void showPage(Page page, std::map<QString, QByteArray> pictures);

    void render(const Text& text) override;

private:
    Kind kind_;
    std::shared_ptr<const Page> content_;
    PagePictures pictures_;
    int remote_pictures_ = 0;
    bool blocked_ = false;
    bool counted_diagram_ = false;
    bool asked_ = false;
    QString menu_link_; // where the menu opened
    std::set<std::int32_t> ticked_;
};

} // namespace ord
