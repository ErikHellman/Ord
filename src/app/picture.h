// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "worker.h"

#include <QColor>
#include <QImage>
#include <QObject>
#include <QPointF>
#include <QQuickItem>
#include <QSizeF>
#include <QTimer>
#include <QtQmlIntegration/qqmlintegration.h>

#include <memory>
#include <optional>

namespace ord {

// What a PictureView shows. It also keeps the zoom, because a view can come and go.
class Picture : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by a viewer")
    // "1920 × 1080"
    Q_PROPERTY(QString dimensions READ dimensions NOTIFY changed FINAL)
    Q_PROPERTY(bool ready READ isReady NOTIFY changed FINAL)

public:
    using QObject::QObject;

    // A sharper image of a part, in units of the picture
    struct Detail {
        QImage image;
        QRectF part;
    };

    // In pixels, or in the units of a drawing
    QSizeF size() const { return size_; }
    const QImage& image() const { return image_; }
    const Detail& detail() const { return detail_; }
    bool isReady() const { return !image_.isNull(); }
    QString dimensions() const;
    // A drawing is sharp at each size.
    virtual bool isDrawing() const { return false; }
    // The view shows this part, with so many pixels for each unit.
    virtual void want(const QRectF& /*part*/, double /*scale*/) {}
    // Nobody looks at it, so an animation stops.
    virtual void setShown(bool /*shown*/) {}
    virtual void pauseOrPlay() {}

    // Relative to the actual size. Nothing: it fits.
    std::optional<double> zoom;
    QPointF center; // in units of the picture

Q_SIGNALS:
    void changed();
    void detailChanged();
    void zoomWanted(double factor); // 0: to fit

protected:
    void setImage(const QImage& image, const QSizeF& size);
    void setDetail(const Detail& detail);

private:
    QSizeF size_;
    QImage image_;
    Detail detail_;
};

// A picture of a file, also one that moves
class FilePicture : public Picture {
    Q_OBJECT

public:
    explicit FilePicture(QObject* parent = nullptr);
    ~FilePicture() override;

    void open(const QString& file);
    const QString& format() const { return format_; }
    void setShown(bool shown) override;
    void pauseOrPlay() override;

Q_SIGNALS:
    void failed(const QString& reason);

private:
    class Reader; // on the thread of the worker
    struct Frame {
        QImage image;
        QString format;
        QString error;
        int delay_ms = -1; // until the next one, or -1 if there is none
    };
    void read();
    void arrived(const Frame& frame);
    void step();

    std::shared_ptr<Reader> reader_;
    QString format_;
    std::optional<Frame> next_;
    int delay_ms_ = -1; // of the frame that shows
    bool shown_ = true;
    bool paused_ = false;
    bool waited_ = false; // the time of the frame is over
    QTimer timer_;
    Worker worker_;
};

// Shows a picture at its actual size, or smaller to fit. The zoom is around the pointer.
class PictureView : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(ord::Picture* picture READ picture WRITE setPicture NOTIFY pictureChanged FINAL)
    Q_PROPERTY(double inset MEMBER inset_ NOTIFY lookChanged FINAL)
    // Two colors below transparent parts
    Q_PROPERTY(QColor light MEMBER light_ NOTIFY lookChanged FINAL)
    Q_PROPERTY(QColor dark MEMBER dark_ NOTIFY lookChanged FINAL)
    // "45 %"
    Q_PROPERTY(QString zoomText READ zoomText NOTIFY moved FINAL)

public:
    explicit PictureView(QQuickItem* parent = nullptr);
    ~PictureView() override;

    Picture* picture() const { return picture_; }
    void setPicture(Picture* picture);
    QString zoomText() const;
    // Where the picture is in this item
    QRectF area() const;

    Q_INVOKABLE void zoomAt(QPointF point, double factor);
    Q_INVOKABLE void fit();
    void moveBy(QPointF distance);

Q_SIGNALS:
    void pictureChanged();
    void lookChanged();
    void moved();

protected:
    void geometryChange(const QRectF& now, const QRectF& before) override;
    void itemChange(ItemChange change, const ItemChangeData& data) override;
    QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData* data) override;
    void keyPressEvent(QKeyEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    double actual() const; // the scale of the actual size
    double fitting() const;
    double scale() const;
    void clamp();
    void hasMoved();

    QPointer<Picture> picture_;
    double inset_ = 0;
    QColor light_ = Qt::white;
    QColor dark_ = Qt::lightGray;
    std::optional<QPointF> drag_;
    QTimer detail_timer_;
};

} // namespace ord
