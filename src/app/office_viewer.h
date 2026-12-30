// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "pdf_viewer.h"

namespace ord {

// A document of an office app. LibreOffice makes a PDF of it, and that shows.
class OfficeViewer : public PdfViewer {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the document")

public:
    OfficeViewer(std::filesystem::path file, QString app, QObject* parent = nullptr);

    QString format() const override { return app_; }
    bool isOffice() const override { return true; }

protected:
    Opener opener() const override;

private:
    QString app_;
};

} // namespace ord
