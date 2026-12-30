// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/language.h"

#include <algorithm>
#include <array>
#include <string>

namespace ord {
namespace {

constexpr Indentation tab{.tabs = true, .width = 4};
constexpr Indentation two{.width = 2};
constexpr Indentation four{.width = 4};

// Each line: id, name, extensions, file names, programs, comments, indentation.
constexpr std::array table{
    Language{.id = "text", .name = "Plain Text", .extensions = "txt text"},
    Language{.id = "ada", .name = "Ada", .extensions = "adb ads", .line_comment = "--"},
    Language{
        .id = "asciidoc", .name = "AsciiDoc", .extensions = "adoc asciidoc", .line_comment = "//"},
    Language{.id = "assembly", .name = "Assembly", .extensions = "asm s", .line_comment = ";"},
    Language{.id = "awk",
             .name = "AWK",
             .extensions = "awk",
             .programs = "awk gawk mawk",
             .line_comment = "#"},
    Language{.id = "batch", .name = "Batch File", .extensions = "bat cmd", .line_comment = "REM"},
    Language{.id = "starlark",
             .name = "Bazel",
             .extensions = "bzl bazel star",
             .files = "BUILD WORKSPACE",
             .line_comment = "#",
             .indentation = four},
    Language{
        .id = "c", .name = "C", .extensions = "c h", .line_comment = "//", .indentation = four},
    Language{.id = "csharp",
             .name = "C#",
             .extensions = "cs csx",
             .line_comment = "//",
             .indentation = four},
    Language{.id = "cpp",
             .name = "C++",
             .extensions = "cpp cc cxx c++ hpp hh hxx h++ ipp inl ixx cppm ino cu",
             .line_comment = "//",
             .indentation = four},
    Language{.id = "calendar", .name = "Calendar", .extensions = "ics ical ifb"},
    Language{.id = "clojure",
             .name = "Clojure",
             .extensions = "clj cljs cljc edn",
             .line_comment = ";;",
             .indentation = two},
    Language{.id = "cmake",
             .name = "CMake",
             .extensions = "cmake",
             .files = "CMakeLists.txt",
             .line_comment = "#",
             .indentation = four},
    Language{.id = "css",
             .name = "CSS",
             .extensions = "css",
             .comment_begin = "/*",
             .comment_end = "*/",
             .indentation = two},
    Language{.id = "csv", .name = "CSV", .extensions = "csv tsv psv"},
    Language{.id = "dart",
             .name = "Dart",
             .extensions = "dart",
             .programs = "dart",
             .line_comment = "//",
             .indentation = two},
    Language{.id = "diff", .name = "Diff", .extensions = "diff patch"},
    Language{.id = "dockerfile",
             .name = "Dockerfile",
             .extensions = "dockerfile",
             .files = "Dockerfile Containerfile",
             .line_comment = "#",
             .indentation = four},
    Language{.id = "elixir",
             .name = "Elixir",
             .extensions = "ex exs",
             .programs = "elixir",
             .line_comment = "#",
             .indentation = two},
    Language{.id = "erlang",
             .name = "Erlang",
             .extensions = "erl hrl",
             .programs = "escript",
             .line_comment = "%",
             .indentation = four},
    Language{.id = "fsharp",
             .name = "F#",
             .extensions = "fs fsi fsx",
             .line_comment = "//",
             .indentation = four},
    Language{.id = "fish",
             .name = "Fish",
             .extensions = "fish",
             .programs = "fish",
             .line_comment = "#",
             .indentation = four},
    Language{.id = "fortran",
             .name = "Fortran",
             .extensions = "f f90 f95 f03 f08 for",
             .line_comment = "!",
             .indentation = two},
    Language{.id = "gitcommit",
             .name = "Git Message",
             .files = "COMMIT_EDITMSG MERGE_MSG TAG_EDITMSG git-rebase-todo",
             .line_comment = "#"},
    Language{.id = "glsl",
             .name = "GLSL",
             .extensions = "glsl vert frag geom comp tesc tese",
             .line_comment = "//",
             .indentation = four},
    Language{.id = "go",
             .name = "Go",
             .extensions = "go",
             .files = "go.mod go.work",
             .line_comment = "//",
             .indentation = tab},
    Language{.id = "graphql",
             .name = "GraphQL",
             .extensions = "graphql gql",
             .line_comment = "#",
             .indentation = two},
    Language{.id = "groovy",
             .name = "Groovy",
             .extensions = "groovy gradle gvy",
             .files = "Jenkinsfile",
             .programs = "groovy",
             .line_comment = "//",
             .indentation = four},
    Language{.id = "haskell",
             .name = "Haskell",
             .extensions = "hs lhs cabal",
             .programs = "runhaskell stack",
             .line_comment = "--",
             .indentation = two},
    Language{.id = "hcl",
             .name = "HCL",
             .extensions = "hcl nomad",
             .line_comment = "#",
             .indentation = two},
    Language{.id = "html",
             .name = "HTML",
             .extensions = "html htm xhtml vue svelte astro",
             .comment_begin = "<!--",
             .comment_end = "-->",
             .indentation = two},
    Language{.id = "ignore",
             .name = "Ignore File",
             .files = ".gitignore .dockerignore .npmignore .ignore .gitattributes .eslintignore "
                      ".prettierignore",
             .line_comment = "#"},
    Language{.id = "ini",
             .name = "INI",
             .extensions = "ini cfg conf cnf desktop service socket timer mount target path "
                           "network netdev link container volume properties",
             .files = ".gitconfig .gitmodules .editorconfig .npmrc .hgrc fstab hosts pacman.conf",
             .line_comment = "#"},
    Language{.id = "java",
             .name = "Java",
             .extensions = "java jav",
             .line_comment = "//",
             .indentation = four},
    Language{.id = "javascript",
             .name = "JavaScript",
             .extensions = "js mjs cjs jsx es6",
             .programs = "node",
             .line_comment = "//",
             .indentation = two},
    Language{.id = "json",
             .name = "JSON",
             .extensions = "json jsonl ndjson geojson webmanifest har ipynb tfstate avsc map",
             .files = ".babelrc .eslintrc .prettierrc .swcrc composer.lock Pipfile.lock flake.lock",
             .indentation = two},
    Language{.id = "jsonc",
             .name = "JSON with Comments",
             .extensions = "jsonc json5 code-workspace",
             .files = "tsconfig.json jsconfig.json devcontainer.json",
             .line_comment = "//",
             .indentation = two},
    Language{.id = "julia",
             .name = "Julia",
             .extensions = "jl",
             .programs = "julia",
             .line_comment = "#",
             .indentation = four},
    Language{.id = "just",
             .name = "Just",
             .extensions = "just",
             .files = "justfile Justfile .justfile",
             .line_comment = "#",
             .indentation = four},
    Language{.id = "kotlin",
             .name = "Kotlin",
             .extensions = "kt kts",
             .programs = "kotlin",
             .line_comment = "//",
             .indentation = four},
    Language{.id = "latex",
             .name = "LaTeX",
             .extensions = "tex sty cls bib ltx",
             .line_comment = "%",
             .indentation = two},
    Language{.id = "lisp",
             .name = "Lisp",
             .extensions = "lisp lsp cl el scm ss rkt",
             .files = ".emacs",
             .programs = "sbcl guile racket",
             .line_comment = ";;",
             .indentation = two},
    Language{.id = "log", .name = "Log", .extensions = "log out err"},
    Language{.id = "lua",
             .name = "Lua",
             .extensions = "lua luau rockspec",
             .programs = "lua luajit",
             .line_comment = "--",
             .indentation = four},
    Language{.id = "mail", .name = "Mail", .extensions = "eml mbox"},
    Language{.id = "makefile",
             .name = "Makefile",
             .extensions = "mk mak make",
             .files = "Makefile makefile GNUmakefile Makefile.am Makefile.in",
             .programs = "make",
             .line_comment = "#",
             .indentation = tab},
    Language{.id = "markdown",
             .name = "Markdown",
             .extensions = "md markdown mdown mkd mdx mdwn",
             .files = "README",
             .comment_begin = "<!--",
             .comment_end = "-->",
             .indentation = two},
    Language{.id = "meson",
             .name = "Meson",
             .files = "meson.build meson_options.txt meson.options",
             .line_comment = "#",
             .indentation = two},
    Language{.id = "nginx",
             .name = "Nginx",
             .extensions = "nginx nginxconf",
             .files = "nginx.conf",
             .line_comment = "#",
             .indentation = four},
    Language{
        .id = "nix", .name = "Nix", .extensions = "nix", .line_comment = "#", .indentation = two},
    Language{.id = "nushell",
             .name = "Nushell",
             .extensions = "nu",
             .programs = "nu",
             .line_comment = "#",
             .indentation = four},
    Language{.id = "objc",
             .name = "Objective-C",
             .extensions = "m mm",
             .line_comment = "//",
             .indentation = four},
    Language{.id = "ocaml",
             .name = "OCaml",
             .extensions = "ml mli",
             .programs = "ocaml",
             .comment_begin = "(*",
             .comment_end = "*)",
             .indentation = two},
    Language{.id = "opentofu",
             .name = "OpenTofu",
             .extensions = "tofu",
             .files = ".tofutest.hcl .tofurc",
             .line_comment = "#",
             .indentation = two},
    Language{.id = "pascal",
             .name = "Pascal",
             .extensions = "pas pp dpr lpr",
             .line_comment = "//",
             .indentation = two},
    Language{.id = "perl",
             .name = "Perl",
             .extensions = "pl pm t pod",
             .programs = "perl",
             .line_comment = "#",
             .indentation = four},
    Language{.id = "php",
             .name = "PHP",
             .extensions = "php phtml php3 php4 php5",
             .programs = "php",
             .line_comment = "//",
             .indentation = four},
    Language{.id = "powershell",
             .name = "PowerShell",
             .extensions = "ps1 psm1 psd1",
             .programs = "pwsh powershell",
             .line_comment = "#",
             .indentation = four},
    Language{.id = "protobuf",
             .name = "Protocol Buffers",
             .extensions = "proto",
             .line_comment = "//",
             .indentation = two},
    Language{.id = "python",
             .name = "Python",
             .extensions = "py pyw pyi pyx",
             .files = "SConstruct SConscript wscript",
             .programs = "python python2 python3 uv",
             .line_comment = "#",
             .indentation = four},
    Language{
        .id = "qml", .name = "QML", .extensions = "qml", .line_comment = "//", .indentation = four},
    Language{.id = "r",
             .name = "R",
             .extensions = "r rmd",
             .files = ".Rprofile",
             .programs = "Rscript",
             .line_comment = "#",
             .indentation = two},
    Language{
        .id = "rst", .name = "reStructuredText", .extensions = "rst rest", .line_comment = ".."},
    Language{.id = "rtf", .name = "Rich Text", .extensions = "rtf"},
    Language{.id = "ruby",
             .name = "Ruby",
             .extensions = "rb rake gemspec ru erb podspec",
             .files = "Gemfile Rakefile Podfile Vagrantfile Brewfile Fastfile",
             .programs = "ruby",
             .line_comment = "#",
             .indentation = two},
    Language{.id = "rust",
             .name = "Rust",
             .extensions = "rs",
             .programs = "rust-script",
             .line_comment = "//",
             .indentation = four},
    Language{.id = "sass",
             .name = "Sass",
             .extensions = "scss sass less styl",
             .line_comment = "//",
             .indentation = two},
    Language{.id = "scala",
             .name = "Scala",
             .extensions = "scala sc sbt",
             .programs = "scala",
             .line_comment = "//",
             .indentation = two},
    Language{.id = "shell",
             .name = "Shell",
             .extensions = "sh bash zsh ksh ebuild eclass install env",
             .files = ".bashrc .bash_profile .bash_aliases .bash_logout .profile .zshrc .zshenv "
                      ".zprofile .zlogin PKGBUILD APKBUILD .env .envrc bashrc profile",
             .programs = "sh bash zsh dash ksh ash",
             .line_comment = "#",
             .indentation = two},
    Language{.id = "sql",
             .name = "SQL",
             .extensions = "sql ddl dml psql",
             .line_comment = "--",
             .indentation = four},
    Language{.id = "ssh",
             .name = "SSH Config",
             .files = "ssh_config sshd_config",
             .line_comment = "#",
             .indentation = four},
    Language{.id = "swift",
             .name = "Swift",
             .extensions = "swift swiftinterface",
             .programs = "swift",
             .line_comment = "//",
             .indentation = four},
    Language{.id = "terraform",
             .name = "Terraform",
             .extensions = "tf tfvars tfbackend",
             .files = ".tftest.hcl .tfmock.hcl .tfstack.hcl .tfdeploy.hcl .tfquery.hcl "
                      ".tfcomponent.hcl .terraformrc .terraform.lock.hcl",
             .line_comment = "#",
             .indentation = two},
    Language{.id = "toml",
             .name = "TOML",
             .extensions = "toml",
             .files = "Cargo.lock poetry.lock uv.lock Pipfile",
             .line_comment = "#",
             .indentation = two},
    Language{
        .id = "tsx", .name = "TSX", .extensions = "tsx", .line_comment = "//", .indentation = two},
    Language{.id = "typescript",
             .name = "TypeScript",
             .extensions = "ts mts cts",
             .programs = "deno bun ts-node tsx",
             .line_comment = "//",
             .indentation = two},
    Language{.id = "typst",
             .name = "Typst",
             .extensions = "typ",
             .line_comment = "//",
             .indentation = two},
    Language{.id = "verilog",
             .name = "Verilog",
             .extensions = "v sv vh svh",
             .line_comment = "//",
             .indentation = two},
    Language{.id = "vhdl",
             .name = "VHDL",
             .extensions = "vhd vhdl",
             .line_comment = "--",
             .indentation = two},
    Language{.id = "vim",
             .name = "Vim Script",
             .extensions = "vim",
             .files = ".vimrc .gvimrc vimrc",
             .programs = "vim nvim",
             .line_comment = "\"",
             .indentation = two},
    Language{.id = "wgsl",
             .name = "WGSL",
             .extensions = "wgsl",
             .line_comment = "//",
             .indentation = four},
    Language{.id = "xml",
             .name = "XML",
             .extensions = "xml svg xsl xslt xsd rss atom plist ui qrc gpx kml csproj vcxproj "
                           "fsproj props targets resx storyboard xib entitlements glade",
             .comment_begin = "<!--",
             .comment_end = "-->",
             .indentation = two},
    Language{.id = "yaml",
             .name = "YAML",
             .extensions = "yaml yml",
             .files = ".clang-format .clang-tidy .clangd CITATION.cff .yamllint pnpm-lock.yaml",
             .line_comment = "#",
             .indentation = two},
    Language{.id = "zig",
             .name = "Zig",
             .extensions = "zig zon",
             .line_comment = "//",
             .indentation = four},
};

std::string lower(std::string_view text) {
    std::string result(text);
    std::ranges::transform(result, result.begin(), [](unsigned char c) {
        return static_cast<char>(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
    });
    return result;
}

// Calls `test` with each word, until it is true.
template <typename Test>
bool any_word(std::string_view words, Test test) {
    while (!words.empty()) {
        const std::size_t end = std::min(words.find(' '), words.size());
        if (test(words.substr(0, end))) {
            return true;
        }
        words.remove_prefix(std::min(end + 1, words.size()));
    }
    return false;
}

const Language* by_name(std::string_view name) {
    const auto complete = std::ranges::find_if(table, [name](const Language& language) {
        return any_word(language.files, [name](std::string_view file) { return file == name; });
    });
    if (complete != table.end()) {
        return &*complete;
    }
    const auto ending = std::ranges::find_if(table, [name](const Language& language) {
        return any_word(language.files, [name](std::string_view file) {
            return file.starts_with('.') && file.find('.', 1) != std::string_view::npos &&
                   name.ends_with(file);
        });
    });
    return ending != table.end() ? &*ending : nullptr;
}

const Language* by_extension(std::string_view extension) {
    const std::string wanted = lower(extension);
    const auto found = std::ranges::find_if(table, [&](const Language& language) {
        return any_word(language.extensions, [&](std::string_view word) { return word == wanted; });
    });
    return found != table.end() ? &*found : nullptr;
}

const Language* by_first_line(std::string_view line) {
    if (line.starts_with("<?xml")) {
        return language_by_id("xml");
    }
    if (lower(line.substr(0, 14)).starts_with("<!doctype html")) {
        return language_by_id("html");
    }
    if (!line.starts_with("#!")) {
        return nullptr;
    }
    // #!/usr/bin/env -S python3 -u, or #!/bin/sh
    line.remove_prefix(2);
    const Language* found = nullptr;
    any_word(line, [&](std::string_view word) {
        word = word.substr(word.find_last_of('/') + 1);
        if (word.empty() || word == "env" || word.starts_with('-') || word.contains('=')) {
            return false;
        }
        // python3.12 is python3
        const std::string_view program = word.substr(0, word.find('.'));
        const auto same = std::ranges::find_if(table, [program](const Language& language) {
            return any_word(language.programs,
                            [program](std::string_view known) { return known == program; });
        });
        found = same != table.end() ? &*same : nullptr;
        return true;
    });
    return found;
}

} // namespace

std::span<const Language> languages() {
    return table;
}

const Language& plain_text() {
    return table.front();
}

const Language* language_by_id(std::string_view id) {
    const auto found = std::ranges::find(table, id, &Language::id);
    return found != table.end() ? &*found : nullptr;
}

const Language& language_of(const std::filesystem::path& file, std::string_view first_line) {
    std::string name = file.filename().string();
    // A backup has the format of its original.
    for (const std::string_view backup : {"~", ".bak", ".orig", ".pacnew", ".pacsave", ".rpmnew"}) {
        if (name.size() > backup.size() && name.ends_with(backup)) {
            name.erase(name.size() - backup.size());
            break;
        }
    }
    if (const Language* language = by_name(name)) {
        return *language;
    }
    if (name == "config" && file.parent_path().filename() == ".ssh") {
        return *language_by_id("ssh");
    }
    if (const std::size_t dot = name.find_last_of('.'); dot != std::string::npos && dot > 0) {
        if (const Language* language = by_extension(std::string_view(name).substr(dot + 1))) {
            return *language;
        }
    }
    // Dockerfile.dev, Makefile.linux
    if (const std::size_t dot = name.find('.'); dot != std::string::npos && dot > 0) {
        if (const Language* language = by_name(name.substr(0, dot));
            language != nullptr && language->id != "markdown") {
            return *language;
        }
    }
    const Language* language = by_first_line(first_line);
    return language != nullptr ? *language : plain_text();
}

} // namespace ord
