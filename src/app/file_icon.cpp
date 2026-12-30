// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "file_icon.h"

#include "core/language.h"

#include <algorithm>
#include <array>
#include <string_view>

namespace ord {

using namespace Qt::StringLiterals;

namespace {

struct Entry {
    std::string_view language;
    QLatin1StringView shape;
    std::optional<SyntaxKind> color;
};

constexpr auto code = "code"_L1;
constexpr auto data = "braces"_L1;
constexpr auto settings = "gear"_L1;
constexpr auto script = "terminal"_L1;
constexpr auto document = "document"_L1;

// A language that is not here has the shape of code and no color.
constexpr std::array entries{
    Entry{"text", document, {}},
    Entry{"log", document, {}},
    Entry{"markdown", document, SyntaxKind::Function},
    Entry{"asciidoc", document, SyntaxKind::Function},
    Entry{"rst", document, SyntaxKind::Function},
    Entry{"latex", document, SyntaxKind::Function},
    Entry{"typst", document, SyntaxKind::Function},
    Entry{"rtf", document, {}},
    Entry{"mail", document, {}},
    Entry{"calendar", document, {}},
    Entry{"gitcommit", document, {}},
    Entry{"diff", document, SyntaxKind::Property},
    Entry{"csv", "table"_L1, {}},
    Entry{"sql", "database"_L1, SyntaxKind::Escape},
    Entry{"json", data, SyntaxKind::Attribute},
    Entry{"jsonc", data, SyntaxKind::Attribute},
    Entry{"yaml", settings, SyntaxKind::Property},
    Entry{"toml", settings, SyntaxKind::Property},
    Entry{"ini", settings, SyntaxKind::Property},
    Entry{"ignore", settings, {}},
    Entry{"ssh", settings, {}},
    Entry{"nginx", settings, {}},
    Entry{"dockerfile", settings, SyntaxKind::Function},
    Entry{"makefile", settings, {}},
    Entry{"cmake", settings, SyntaxKind::Keyword},
    Entry{"meson", settings, {}},
    Entry{"just", settings, {}},
    Entry{"hcl", settings, SyntaxKind::Tag},
    Entry{"terraform", settings, SyntaxKind::Tag},
    Entry{"opentofu", settings, SyntaxKind::Tag},
    Entry{"shell", script, SyntaxKind::String},
    Entry{"fish", script, SyntaxKind::String},
    Entry{"nushell", script, SyntaxKind::String},
    Entry{"batch", script, SyntaxKind::String},
    Entry{"powershell", script, SyntaxKind::String},
    Entry{"awk", script, SyntaxKind::String},
    Entry{"swift", code, SyntaxKind::Number},
    Entry{"javascript", code, SyntaxKind::Attribute},
    Entry{"typescript", code, SyntaxKind::Function},
    Entry{"tsx", code, SyntaxKind::Function},
    Entry{"go", code, SyntaxKind::Function},
    Entry{"python", code, SyntaxKind::String},
    Entry{"rust", code, SyntaxKind::Property},
    Entry{"html", code, SyntaxKind::Tag},
    Entry{"xml", code, SyntaxKind::Tag},
    Entry{"ruby", code, SyntaxKind::Tag},
    Entry{"java", code, SyntaxKind::Tag},
    Entry{"kotlin", code, SyntaxKind::Type},
    Entry{"csharp", code, SyntaxKind::Type},
    Entry{"css", code, SyntaxKind::Type},
    Entry{"sass", code, SyntaxKind::Type},
    Entry{"c", code, SyntaxKind::Keyword},
    Entry{"cpp", code, SyntaxKind::Keyword},
    Entry{"objc", code, SyntaxKind::Keyword},
    Entry{"zig", code, SyntaxKind::Keyword},
    Entry{"qml", code, SyntaxKind::Keyword},
};

} // namespace

FileIcon icon_of(const std::filesystem::path& file) {
    const std::string_view language = language_of(file, {}).id;
    const auto found = std::ranges::find(entries, language, &Entry::language);
    return found != entries.end() ? FileIcon{.shape = found->shape, .color = found->color}
                                  : FileIcon{.shape = code, .color = {}};
}

} // namespace ord
