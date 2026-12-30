// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/language.h"

#include <gtest/gtest.h>

#include <fstream>
#include <set>

namespace ord {
namespace {

std::string_view language(std::string_view file, std::string_view first_line = {}) {
    return language_of(file, first_line).id;
}

TEST(Language, IsKnownByTheNameOfTheFile) {
    EXPECT_EQ(language("a/b.CPP"), "cpp");
    EXPECT_EQ(language("main.go"), "go");
    EXPECT_EQ(language("CMakeLists.txt"), "cmake");
    EXPECT_EQ(language("notes.txt"), "text");
    EXPECT_EQ(language("tsconfig.json"), "jsonc");
    EXPECT_EQ(language("package.json"), "json");
    EXPECT_EQ(language("a.tf"), "terraform");
    EXPECT_EQ(language("x.tftest.hcl"), "terraform");
    EXPECT_EQ(language("x.tofutest.hcl"), "opentofu");
    EXPECT_EQ(language("terragrunt.hcl"), "hcl");
    EXPECT_EQ(language(".terraform.lock.hcl"), "terraform");
    EXPECT_EQ(language("Dockerfile.dev"), "dockerfile");
    EXPECT_EQ(language("/home/me/.ssh/config"), "ssh");
    EXPECT_EQ(language("pacman.conf.pacnew"), "ini");
    EXPECT_EQ(language("main.rs~"), "rust");
    EXPECT_EQ(language(".bashrc"), "shell");
    EXPECT_EQ(language(".hidden"), "text");
    EXPECT_EQ(language(""), "text");
}

TEST(Language, IsKnownByTheFirstLine) {
    EXPECT_EQ(language("run", "#!/bin/sh"), "shell");
    EXPECT_EQ(language("run", "#! /usr/bin/env python3.12 -u"), "python");
    EXPECT_EQ(language("run", "#!/usr/bin/env -S A=1 node"), "javascript");
    EXPECT_EQ(language("run", "#!/opt/unknown"), "text");
    EXPECT_EQ(language("run", "#!"), "text");
    EXPECT_EQ(language("data", "<?xml version=\"1.0\"?>"), "xml");
    EXPECT_EQ(language("page", "<!DOCTYPE HTML>"), "html");
    EXPECT_EQ(language("run.py", "#!/bin/sh"), "python"); // the name has priority
}

TEST(Language, HasUniqueNames) {
    std::set<std::string_view> ids;
    std::set<std::string_view> extensions;
    for (const Language& one : languages()) {
        EXPECT_TRUE(ids.insert(one.id).second) << one.id;
        EXPECT_EQ(one.comment_begin.empty(), one.comment_end.empty());
        for (std::string_view rest = one.extensions; !rest.empty();) {
            const std::size_t end = std::min(rest.find(' '), rest.size());
            EXPECT_TRUE(extensions.insert(rest.substr(0, end)).second) << rest.substr(0, end);
            rest.remove_prefix(std::min(end + 1, rest.size()));
        }
    }
    EXPECT_EQ(language_by_id("swift")->name, "Swift");
    EXPECT_EQ(language_by_id("nothing"), nullptr);
}

TEST(IndentationOfText, IsThatOfItsLines) {
    const auto detect = [](std::string_view text) { return detect_indentation(Text(text)); };
    EXPECT_EQ(detect("a\nb\n"), std::nullopt);
    EXPECT_EQ(detect("a\n  b\n    c\nd\n"), (Indentation{.width = 2}));
    EXPECT_EQ(detect("a\n    b\n    c\n        d\n"), (Indentation{.width = 4}));
    EXPECT_EQ(detect("a\n\tb\n\t\tc\n"), (Indentation{.tabs = true}));
    EXPECT_EQ(detect("a\n\tb\n  c\n"), (Indentation{.tabs = true})); // half of them
    EXPECT_EQ(detect("/*\n * x\n * y\n */\nint a() {\n   b\n}"), (Indentation{.width = 3}));
    EXPECT_EQ(detect("a\n\n   \n"), std::nullopt);
    EXPECT_EQ(detect("a\n" + std::string(40, ' ') + "b"), std::nullopt);
}

TEST(EditorConfigFile, MatchesPatterns) {
    EXPECT_TRUE(matches_glob("*.js", "a.js"));
    EXPECT_FALSE(matches_glob("*.js", "a/b.js"));
    EXPECT_TRUE(matches_glob("**/*.js", "a/b.js"));
    EXPECT_TRUE(matches_glob("**/*.js", "b.js"));
    EXPECT_TRUE(matches_glob("src/**.c", "src/a/b/c.c"));
    EXPECT_TRUE(matches_glob("*.{js,t{s,sx}}", "a.tsx"));
    EXPECT_FALSE(matches_glob("*.{js,ts}", "a.css"));
    EXPECT_TRUE(matches_glob("{single}.x", "{single}.x"));
    EXPECT_TRUE(matches_glob("file{1..12}", "file10"));
    EXPECT_FALSE(matches_glob("file{1..12}", "file13"));
    EXPECT_TRUE(matches_glob("[a-c]?[!x]", "bäy"));
    EXPECT_FALSE(matches_glob("[a-c]?[!x]", "bäx"));
    EXPECT_FALSE(matches_glob("a?b", "a/b"));
    EXPECT_TRUE(matches_glob("\\*", "*"));
    EXPECT_FALSE(matches_glob("\\*", "a"));
    EXPECT_FALSE(matches_glob("{a", "a"));
    // Must end soon.
    EXPECT_FALSE(matches_glob("*a*a*a*a*a*a*a*a*a*a*a*b", std::string(200, 'a')));
}

TEST(EditorConfigFile, GivesTheRulesOfAFile) {
    const auto rules = [](std::string_view content, std::string_view path) {
        EditorConfig config;
        add_editorconfig(content, path, config);
        return config;
    };
    constexpr std::string_view content = "root = true\n; note\n[*]\nindent_style = space\n"
                                         "indent_size=2\r\nend_of_line = LF\n"
                                         "[Makefile]\nindent_style = Tab\ntab_width: 8\n"
                                         "[*.py]\nindent_size = 4\nmax_line_length=99\n"
                                         "[/lib/*.c]\nindent_size = 3\n"
                                         "[*.txt]\nindent_style = unset\nindent_size = unset\n";
    EXPECT_EQ(rules(content, "a/b.js").indentation(), (Indentation{.width = 2}));
    EXPECT_EQ(rules(content, "a/b.js").end_of_line, "lf");
    EXPECT_EQ(rules(content, "Makefile").indentation(), (Indentation{.tabs = true, .width = 8}));
    EXPECT_EQ(rules(content, "x/y.py").indentation(), (Indentation{.width = 4}));
    EXPECT_EQ(rules(content, "x/y.py").max_line_length, 99);
    EXPECT_EQ(rules(content, "lib/a.c").indentation(), (Indentation{.width = 3}));
    EXPECT_EQ(rules(content, "x/lib/a.c").indentation(), (Indentation{.width = 2}));
    EXPECT_EQ(rules(content, "a.txt").indentation(), std::nullopt);
    EXPECT_EQ(rules("[*]\nindent_size = 99", "a").indentation(), (Indentation{.width = 8}));
    EXPECT_EQ(rules("nonsense\n[\n=\n[*]\nindent_size = x", "a").indentation(), std::nullopt);
}

TEST(EditorConfigFile, IsReadFromAllFoldersAbove) {
    namespace fs = std::filesystem;
    const fs::path folder = fs::path(testing::TempDir()) / "ord_editorconfig";
    fs::remove_all(folder);
    fs::create_directories(folder / "a/b");
    std::ofstream(folder / ".editorconfig") << "root=true\n[*]\nindent_style=space\nindent_size=2\n"
                                               "[a/b/*.c]\nmax_line_length=70\n";
    std::ofstream(folder / "a/.editorconfig") << "[*]\nindent_size=6\n";
    const EditorConfig config = read_editorconfig(folder / "a/b/x.c");
    EXPECT_EQ(config.indentation(), (Indentation{.width = 6})); // the nearest one counts
    EXPECT_EQ(config.max_line_length, 70);
    fs::remove_all(folder);
}

} // namespace
} // namespace ord
