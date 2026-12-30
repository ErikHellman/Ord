// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/archive.h"
#include "fuzz.h"

int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    static const fuzz::Folder folder;
    const std::string_view bytes = fuzz::Input(data, size).rest();
    if (ord::archive_format(bytes).empty()) {
        return -1;
    }
    folder.write("archive", bytes);
    const auto tree = ord::read_archive(folder.path() / "archive");
    if (!tree) {
        return 0;
    }
    std::size_t seen = tree->top.size();
    std::size_t files = 0;
    for (std::size_t i = 0; i < tree->nodes.size(); ++i) {
        const auto& node = tree->nodes[i];
        fuzz::check(!node.name.empty() && node.parent < static_cast<std::int32_t>(i));
        fuzz::check(node.folder || node.children.empty());
        files += node.folder ? 0 : 1;
        seen += node.children.size();
        for (const std::int32_t child : node.children) {
            fuzz::check(tree->nodes[static_cast<std::size_t>(child)].parent ==
                        static_cast<std::int32_t>(i));
        }
    }
    fuzz::check(seen == tree->nodes.size() && files == tree->files);
    return 0;
}
