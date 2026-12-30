// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "background.h"
#include "viewer.h"

#include <QByteArray>
#include <QVariant>

#include <optional>
#include <string_view>

namespace ord {

// By the first bytes: it can be one, or a provisioning profile of Apple.
bool is_certificate(std::string_view first);

// What a certificate or a provisioning profile says. Ord does not check whether it is true.
struct CertificateText {
    QString title;
    QString subtitle;
    QVariantList facts;
};
std::optional<CertificateText> read_certificate(const QByteArray& bytes);

class CertificateViewer : public Viewer {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the document")
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL)
    Q_PROPERTY(QString subtitle READ subtitle NOTIFY changed FINAL)
    Q_PROPERTY(QVariantList facts READ facts NOTIFY changed FINAL)

public:
    explicit CertificateViewer(std::filesystem::path file, QObject* parent = nullptr);

    QString page() const override { return QStringLiteral("CertificatePage.qml"); }
    void checkDisk() override;

    QString title() const { return text_.title; }
    QString subtitle() const { return text_.subtitle; }
    QVariantList facts() const { return text_.facts; }

Q_SIGNALS:
    void changed();

private:
    void open();

    std::filesystem::path file_;
    FileStamp stamp_;
    CertificateText text_;
    Background background_;
};

} // namespace ord
