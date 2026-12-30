// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "office_viewer.h"

#include "core/office.h"

#include <utility>

namespace ord {

OfficeViewer::OfficeViewer(std::filesystem::path file, QString app, QObject* parent)
    : PdfViewer(std::move(file), parent, true), app_(std::move(app)) {
    start();
}

PdfViewer::Opener OfficeViewer::opener() const {
    return [file = file()](const std::string& password, const std::stop_token& stop) {
        Opened opened;
        const OfficeResult result =
            with_pdf_of(file, password, stop, [&](const std::filesystem::path& made) {
                // The file goes away after this, but stays readable for the open PDF.
                if (auto pdf = Pdf::open(made)) {
                    opened.pdf = std::move(*pdf);
                } else {
                    opened.error = pdf.error();
                }
            });
        if (result == OfficeResult::NeedsPassword) {
            opened.error = Pdf::Error::NeedsPassword;
        } else if (result == OfficeResult::NoLibreOffice) {
            opened.trouble = tr("Ord shows this kind of document with LibreOffice, and that is not "
                                "installed.");
        } else if (opened.pdf == nullptr && opened.error != Pdf::Error::NoLibrary) {
            opened.trouble = tr("LibreOffice cannot read this document. It can be damaged, or of a "
                                "very old version.");
        }
        return opened;
    };
}

} // namespace ord
