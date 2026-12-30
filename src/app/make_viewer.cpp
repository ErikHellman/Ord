// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "make_viewer.h"

#include "archive_viewer.h"
#include "certificate_viewer.h"
#include "font_viewer.h"
#include "media_viewer.h"
#include "midi_viewer.h"
#include "office_viewer.h"
#include "pdf_viewer.h"
#include "picture_viewer.h"
#include "program_viewer.h"

#include "core/archive.h"
#include "core/file_kind.h"
#include "core/font.h"
#include "core/office.h"
#include "core/program/program.h"

namespace ord {

Viewer* make_viewer(const std::filesystem::path& file, std::string_view first, QObject* parent) {
    if (!picture_format(first).empty()) {
        return new PictureViewer(file, parent);
    }
    if (is_pdf(first)) {
        return new PdfViewer(file, parent);
    }
    if (const std::string_view app = office_app(file, first); !app.empty()) {
        return new OfficeViewer(file, QString::fromUtf8(app), parent);
    }
    if (!archive_format(first).empty()) {
        return new ArchiveViewer(file, parent);
    }
    if (first.starts_with("MThd")) {
        return new MidiViewer(file, parent);
    }
    if (const std::string_view format = media_format(first); !format.empty()) {
        return new MediaViewer(file, QString::fromUtf8(format), parent);
    }
    if (is_program(first)) {
        return new ProgramViewer(file, parent);
    }
    if (is_font(first)) {
        return new FontViewer(file, parent);
    }
    if (is_certificate(first)) {
        return new CertificateViewer(file, parent);
    }
    return nullptr;
}

} // namespace ord
