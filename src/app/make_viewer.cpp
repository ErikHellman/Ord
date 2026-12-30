// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "make_viewer.h"

#include "archive_viewer.h"
#include "picture_viewer.h"

#include "core/archive.h"
#include "core/file_kind.h"

namespace ord {

Viewer* make_viewer(const std::filesystem::path& file, std::string_view first, QObject* parent) {
    if (!picture_format(first).empty()) {
        return new PictureViewer(file, parent);
    }
    if (!archive_format(first).empty()) {
        return new ArchiveViewer(file, parent);
    }
    return nullptr;
}

} // namespace ord
