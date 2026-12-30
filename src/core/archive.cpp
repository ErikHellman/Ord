// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "archive.h"

#include "charset.h"
#include "folder.h"
#include "library.h"

#include <archive.h>
#include <archive_entry.h>

#include <algorithm>
#include <array>
#include <map>
#include <memory>
#include <optional>
#include <ranges>
#include <utility>

namespace ord {
namespace {

using namespace std::string_view_literals;

constexpr std::size_t most_nodes = 500'000;
constexpr std::size_t deepest = 200;
constexpr std::size_t block_size = 65'536;

struct Functions {
    Library library{"libarchive.so.13"};
    decltype(archive_read_new)* read_new = nullptr;
    decltype(archive_read_free)* read_free = nullptr;
    decltype(archive_read_open_filename)* open = nullptr;
    decltype(archive_read_next_header)* next = nullptr;
    decltype(archive_format_name)* format_name = nullptr;
    decltype(::archive_format)* format = nullptr;
    decltype(archive_filter_code)* filter = nullptr;
    decltype(archive_error_string)* error = nullptr;
    decltype(archive_entry_pathname)* path = nullptr;
    decltype(archive_entry_pathname_utf8)* path_utf8 = nullptr;
    decltype(archive_entry_size)* size = nullptr;
    decltype(archive_entry_size_is_set)* has_size = nullptr;
    decltype(archive_entry_filetype)* type = nullptr;
    decltype(archive_entry_is_encrypted)* encrypted = nullptr;
    decltype(archive_entry_hardlink)* hard_link = nullptr;
    // Each one that the library has. No filter that starts another program.
    std::vector<decltype(archive_read_support_filter_gzip)*> filters;
    std::vector<decltype(archive_read_support_format_zip)*> formats;

    Functions() {
        library.find(read_new, "archive_read_new");
        library.find(read_free, "archive_read_free");
        library.find(open, "archive_read_open_filename");
        library.find(next, "archive_read_next_header");
        library.find(format_name, "archive_format_name");
        library.find(format, "archive_format");
        library.find(filter, "archive_filter_code");
        library.find(error, "archive_error_string");
        library.find(path, "archive_entry_pathname");
        library.find(path_utf8, "archive_entry_pathname_utf8");
        library.find(size, "archive_entry_size");
        library.find(has_size, "archive_entry_size_is_set");
        library.find(type, "archive_entry_filetype");
        library.find(encrypted, "archive_entry_is_encrypted");
        library.find(hard_link, "archive_entry_hardlink");
        for (const char* name :
             {"archive_read_support_filter_gzip", "archive_read_support_filter_bzip2",
              "archive_read_support_filter_xz", "archive_read_support_filter_lzma",
              "archive_read_support_filter_zstd", "archive_read_support_filter_lz4",
              "archive_read_support_filter_compress", "archive_read_support_filter_rpm"}) {
            library.find(filters.emplace_back(), name);
        }
        for (const char* name :
             {"archive_read_support_format_zip_seekable", "archive_read_support_format_tar",
              "archive_read_support_format_7zip", "archive_read_support_format_cpio",
              "archive_read_support_format_ar", "archive_read_support_format_rar",
              "archive_read_support_format_rar5", "archive_read_support_format_xar",
              "archive_read_support_format_cab", "archive_read_support_format_lha"}) {
            library.find(formats.emplace_back(), name);
        }
        if (library) {
            const std::unique_ptr<struct archive, decltype(archive_read_free)*> trial(read_new(),
                                                                                      read_free);
            const auto is_missing = [&](auto* support) {
                return support(trial.get()) != ARCHIVE_OK;
            };
            std::erase_if(filters, is_missing); // it would start a program such as gzip
            std::erase_if(formats, is_missing);
        }
    }
};

const Functions& functions() {
    static const Functions all;
    return all;
}

std::string name_of(const Functions& with, struct archive* reader) {
    std::string name;
    switch (static_cast<int>(static_cast<unsigned>(with.format(reader)) &
                             static_cast<unsigned>(ARCHIVE_FORMAT_BASE_MASK))) {
    case ARCHIVE_FORMAT_ZIP:
        name = "ZIP";
        break;
    case ARCHIVE_FORMAT_TAR:
        name = "tar";
        break;
    case ARCHIVE_FORMAT_7ZIP:
        name = "7z";
        break;
    case ARCHIVE_FORMAT_CPIO:
        name = "cpio";
        break;
    case ARCHIVE_FORMAT_AR:
        name = "ar";
        break;
    case ARCHIVE_FORMAT_RAR:
    case ARCHIVE_FORMAT_RAR_V5:
        name = "RAR";
        break;
    case ARCHIVE_FORMAT_XAR:
        name = "xar";
        break;
    case ARCHIVE_FORMAT_CAB:
        name = "CAB";
        break;
    case ARCHIVE_FORMAT_LHA:
        name = "LHA";
        break;
    default: {
        const char* const text = with.format_name(reader);
        name = text != nullptr ? text : "";
    }
    }
    switch (with.filter(reader, 0)) {
    case ARCHIVE_FILTER_GZIP:
        return name + ".gz";
    case ARCHIVE_FILTER_BZIP2:
        return name + ".bz2";
    case ARCHIVE_FILTER_XZ:
        return name + ".xz";
    case ARCHIVE_FILTER_LZMA:
        return name + ".lzma";
    case ARCHIVE_FILTER_ZSTD:
        return name + ".zst";
    case ARCHIVE_FILTER_LZ4:
        return name + ".lz4";
    case ARCHIVE_FILTER_COMPRESS:
        return name + ".Z";
    case ARCHIVE_FILTER_RPM:
        return "RPM";
    default:
        return name;
    }
}

class TreeMaker {
public:
    explicit TreeMaker(ArchiveTree& tree) : tree_(tree) {}

    bool isFull() const { return tree_.nodes.size() >= most_nodes; }

    // A later file with the same path takes the place of an earlier one, as when it is unpacked.
    void add(std::string_view path, bool folder, bool link, std::uint64_t size) {
        std::int32_t parent = -1;
        std::size_t depth = 0;
        while (!path.empty()) {
            const std::size_t slash = path.find('/');
            const std::string_view name = path.substr(0, slash);
            path = slash == std::string_view::npos ? ""sv : path.substr(slash + 1);
            if (name.empty() || name == ".") {
                continue;
            }
            const bool last = path.find_first_not_of('/') == std::string_view::npos;
            if (++depth > deepest && !last) {
                continue;
            }
            parent = child(parent, depth == deepest && !last ? "…"sv : name);
            if (!last || folder) {
                tree_.nodes[static_cast<std::size_t>(parent)].folder = true;
            }
            if (last) {
                break;
            }
        }
        if (parent >= 0 && !folder) {
            ArchiveTree::Node& node = tree_.nodes[static_cast<std::size_t>(parent)];
            node.link = link;
            node.size = size;
        }
    }

    void finish() {
        // A child is always after its folder.
        for (std::size_t i = tree_.nodes.size(); i-- > 0;) {
            const ArchiveTree::Node& node = tree_.nodes[i];
            tree_.files += node.folder ? 0 : 1;
            std::uint64_t& sum = node.parent >= 0
                                     ? tree_.nodes[static_cast<std::size_t>(node.parent)].size
                                     : tree_.size;
            sum += std::min(node.size, ~std::uint64_t{0} - sum);
        }
        order(tree_.top);
        for (ArchiveTree::Node& node : tree_.nodes) {
            order(node.children);
        }
    }

private:
    std::int32_t child(std::int32_t parent, std::string_view name) {
        const auto [place, is_new] = places_.try_emplace(
            {parent, std::string(name)}, static_cast<std::int32_t>(tree_.nodes.size()));
        if (is_new) {
            tree_.nodes.push_back({.name = std::string(name), .parent = parent, .children = {}});
            (parent >= 0 ? tree_.nodes[static_cast<std::size_t>(parent)].children : tree_.top)
                .push_back(place->second);
        }
        return place->second;
    }

    void order(std::vector<std::int32_t>& children) const {
        std::ranges::sort(children, [this](std::int32_t a, std::int32_t b) {
            const ArchiveTree::Node& x = tree_.nodes[static_cast<std::size_t>(a)];
            const ArchiveTree::Node& y = tree_.nodes[static_cast<std::size_t>(b)];
            return x.folder != y.folder ? x.folder : name_before(x.name, y.name);
        });
    }

    ArchiveTree& tree_;
    std::map<std::pair<std::int32_t, std::string>, std::int32_t> places_;
};

} // namespace

std::string_view archive_format(std::string_view first) {
    static constexpr std::array<std::pair<std::string_view, std::string_view>, 18> signatures{{
        {"PK\3\4"sv, "zip"},
        {"PK\5\6"sv, "zip"},
        {"PK\7\x08"sv, "zip"},
        {"7z\xBC\xAF\x27\x1C"sv, "7z"},
        {"Rar!\x1A\7"sv, "rar"},
        {"xar!"sv, "xar"},
        {"MSCF\0\0\0\0"sv, "cab"},
        {"\x1F\x8B\x08"sv, "gzip"},
        {"BZh"sv, "bzip2"},
        {"\xFD"
         "7zXZ\0"sv,
         "xz"},
        {"\x28\xB5\x2F\xFD"sv, "zstd"},
        {"\x04\x22\x4D\x18"sv, "lz4"},
        {"\x1F\x9D"sv, "compress"},
        {"\xED\xAB\xEE\xDB"sv, "rpm"},
        {"070701"sv, "cpio"},
        {"070702"sv, "cpio"},
        {"070707"sv, "cpio"},
        {"!<arch>\ndebian-binary"sv, "deb"},
    }};
    for (const auto& [signature, format] : signatures) {
        if (first.starts_with(signature)) {
            return format;
        }
    }
    return first.size() > 262 && first.substr(257, 5) == "ustar" ? "tar" : ""sv;
}

std::expected<ArchiveTree, ArchiveError> read_archive(const std::filesystem::path& file,
                                                      const std::stop_token& stop) {
    const Functions& with = functions();
    if (!with.library) {
        return std::unexpected(ArchiveError::NoLibrary);
    }
    const std::unique_ptr<struct archive, decltype(archive_read_free)*> reader(with.read_new(),
                                                                               with.read_free);
    for (const auto& support : with.filters) {
        support(reader.get());
    }
    for (const auto& support : with.formats) {
        support(reader.get());
    }
    if (with.open(reader.get(), file.c_str(), block_size) != ARCHIVE_OK) {
        return std::unexpected(ArchiveError::NoArchive);
    }
    ArchiveTree tree;
    TreeMaker maker(tree);
    bool any = false;
    while (true) {
        if (stop.stop_requested()) {
            return std::unexpected(ArchiveError::Stopped);
        }
        if (maker.isFull()) {
            tree.more = true;
            break;
        }
        archive_entry* entry = nullptr;
        const int state = with.next(reader.get(), &entry);
        if (state == ARCHIVE_EOF) {
            break;
        }
        if (state < ARCHIVE_WARN) {
            if (!any) {
                return std::unexpected(ArchiveError::NoArchive);
            }
            const char* const reason = with.error(reader.get());
            tree.problem = reason != nullptr ? to_utf8(reason, "UTF-8") : "?";
            break;
        }
        any = true;
        const char* const utf8 = with.path_utf8(entry);
        const char* const raw = utf8 != nullptr ? utf8 : with.path(entry);
        if (raw == nullptr) {
            continue;
        }
        const std::string_view name = raw;
        const std::string path =
            is_utf8(name) ? std::string(name) : to_utf8(name, "CP437"); // as in old ZIP files
        const auto type = with.type(entry);
        tree.encrypted = tree.encrypted || with.encrypted(entry) != 0;
        const auto size = with.has_size(entry) != 0 ? with.size(entry) : 0;
        maker.add(path, type == AE_IFDIR || path.ends_with('/'),
                  type == AE_IFLNK || with.hard_link(entry) != nullptr,
                  static_cast<std::uint64_t>(std::max<la_int64_t>(size, 0)));
    }
    tree.format = name_of(with, reader.get());
    maker.finish();
    return tree;
}

} // namespace ord
