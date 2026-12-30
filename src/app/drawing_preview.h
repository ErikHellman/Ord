// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "picture.h"
#include "preview.h"

#include <QByteArray>

namespace ord {

// An SVG text. A part gets drawn again when the zoom changes, so it is always sharp.
class Drawing : public Picture {
    Q_OBJECT

public:
    using Picture::Picture;

    struct Result {
        QByteArray svg;
        QSizeF size;
        QImage image;
        QString error;
    };
    // For any thread
    static Result draw(const QByteArray& text);
    // Empty if it is no XML
    static QByteArray withoutLinks(const QByteArray& svg, QString* error = nullptr);

    void show(const Result& result);
    bool isDrawing() const override { return true; }
    void want(const QRectF& part, double scale) override;

private:
    QByteArray svg_;
    std::uint64_t wanted_ = 0;
    Worker worker_;
};

class DrawingPreview : public Preview {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the document")
    Q_PROPERTY(ord::Picture* picture READ picture CONSTANT FINAL)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged FINAL)

public:
    using Preview::Preview;

    QString page() const override { return QStringLiteral("DrawingPage.qml"); }
    bool run(CommandId command) override;
    Picture* picture() { return &drawing_; }
    QString error() const { return error_; }

Q_SIGNALS:
    void errorChanged();

protected:
    void render(const Text& text) override;

private:
    Drawing drawing_;
    QString error_;
};

} // namespace ord
