// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
// The structure of a YAML text, with its comments. Only for the formatter and its rules.
#pragma once

#include "core/format/tree.h"

namespace ord::format {

struct YamlEntry;
struct YamlNode {
    enum class Kind : std::uint8_t { Empty, Text, Block, Map, List, Flow };
    Kind kind = Kind::Empty;
    std::string prefix;       // anchor and tag
    bool prefix_line = false; // the content is on the next line
    std::size_t column = 0;
    bool flush = false; // List: in the column of its name
    // Text: a plain or quoted text or an alias. A longer one has its other lines without their
    // indentation.
    std::vector<std::string> lines;
    std::string header; // Block: "|-", without a digit
    bool digit = false; // Block: the first line starts with spaces
    std::vector<YamlEntry> entries;
    std::vector<Comment> rest; // after the last entry
    Value flow;
    std::vector<Comment> before; // between the name and the value, on lines of their own
    bool new_line = false;       // starts on another line than its name
};
struct YamlEntry {
    std::vector<Comment> before;
    int lines_before = 0;
    std::string key;                // with its anchor and tag
    std::vector<Comment> after_key; // where the value is on other lines
    YamlNode value;
    std::vector<Comment> after;
};
struct YamlDocument {
    std::vector<std::string> directives; // and comments between them
    bool starts = false;                 // "---"
    bool ends = false;                   // "..."
    std::vector<Comment> after_start;
    YamlNode root;
    std::vector<Comment> after; // the root, on its line
    std::vector<Comment> rest;
};

std::vector<YamlDocument> read_yaml(std::string_view text);
// What a text says, without its layout. Equal texts give equal results.
std::string meaning_of(const std::vector<YamlDocument>& documents);

} // namespace ord::format
