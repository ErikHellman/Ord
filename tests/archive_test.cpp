// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/archive.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <format>
#include <fstream>
#include <functional>

using namespace ord;

namespace {

std::string number(std::uint32_t value, std::size_t bytes) {
    std::string result;
    for (std::size_t i = 0; i < bytes; ++i) {
        result += static_cast<char>((value >> (8 * i)) & 0xFFU);
    }
    return result;
}

// Files without content. The size is only what the directory says.
std::string zip(const std::vector<std::pair<std::string, std::uint32_t>>& files) {
    std::string all;
    std::string directory;
    for (const auto& [name, size] : files) {
        const std::string about = number(0x0800, 2) + number(8, 2) + number(0, 4) + number(0, 4) +
                                  number(2, 4) + number(size, 4) +
                                  number(static_cast<std::uint32_t>(name.size()), 2) + number(0, 2);
        directory += "PK\1\2" + number(20, 2) + number(20, 2) + about + number(0, 2) +
                     number(0, 2) + number(0, 2) + number(0, 4) +
                     number(static_cast<std::uint32_t>(all.size()), 4) + name;
        all += "PK\3\4" + number(20, 2) + about + name + number(3, 2);
    }
    const auto count = static_cast<std::uint32_t>(files.size());
    return all + directory + "PK\5\6" + number(0, 4) + number(count, 2) + number(count, 2) +
           number(static_cast<std::uint32_t>(directory.size()), 4) +
           number(static_cast<std::uint32_t>(all.size()), 4) + number(0, 2);
}

std::string tar(const std::vector<std::pair<std::string, char>>& files) {
    std::string all;
    for (const auto& [name, type] : files) {
        std::string head(512, '\0');
        head.replace(0, name.size(), name);
        const std::string size = std::format("{:011o}", type == '0' ? 3 : 0);
        head.replace(100, 7, "0000644");
        head.replace(124, 11, size);
        head.replace(136, 11, "00000000000");
        head.replace(148, 8, 8, ' ');
        head[156] = type;
        head.replace(257, 8, std::string("ustar\00000", 8));
        unsigned sum = 0;
        for (const char c : head) {
            sum += static_cast<unsigned char>(c);
        }
        head.replace(148, 7, std::format("{:06o}", sum) + '\0');
        all += head;
        if (type == '0') {
            all += "abc" + std::string(509, '\0');
        }
    }
    return all + std::string(1024, '\0');
}

std::string show(const ArchiveTree& tree) {
    std::string all;
    const std::function<void(const std::vector<std::int32_t>&, int)> add =
        [&](const std::vector<std::int32_t>& children, int level) {
            for (const std::int32_t i : children) {
                const ArchiveTree::Node& node = tree.nodes[static_cast<std::size_t>(i)];
                all += std::string(static_cast<std::size_t>(level), ' ') + node.name +
                       (node.folder ? "/"
                        : node.link ? "@"
                                    : "") +
                       " " + std::to_string(node.size) + "\n";
                add(node.children, level + 1);
            }
        };
    add(tree.top, 0);
    return all;
}

class Archives : public testing::Test {
protected:
    std::expected<ArchiveTree, ArchiveError> read(const std::string& content) const {
        std::ofstream(file, std::ios::binary) << content;
        return read_archive(file);
    }
    void TearDown() override { std::filesystem::remove(file); }
    std::filesystem::path file = std::filesystem::path(testing::TempDir()) /
                                 (std::string("ord_archive_") +
                                  testing::UnitTest::GetInstance()->current_test_info()->name());
};

} // namespace

TEST_F(Archives, AZipIsATreeWithSizes) {
    const auto tree =
        read(zip({{"b10.txt", 5}, {"b2.txt", 1}, {"src/", 0}, {"src/a/x.c", 40}, {"src/y.c", 2}}));
    ASSERT_TRUE(tree);
    EXPECT_EQ(show(*tree), "src/ 42\n a/ 40\n  x.c 40\n y.c 2\nb2.txt 1\nb10.txt 5\n");
    EXPECT_EQ(tree->format, "ZIP");
    EXPECT_EQ(tree->files, 4U);
    EXPECT_EQ(tree->size, 48U);
    EXPECT_FALSE(tree->encrypted);
}

TEST_F(Archives, ATarWithLinks) {
    const auto tree = read(tar({{"./d/", '5'}, {"./d/f", '0'}, {"./d/l", '2'}, {"/e", '0'}}));
    ASSERT_TRUE(tree);
    EXPECT_EQ(show(*tree), "d/ 3\n f 3\n l@ 0\ne 3\n");
    EXPECT_EQ(tree->format, "tar");
}

TEST_F(Archives, AFileThatEndsTooEarlyShowsWhatIsThere) {
    const std::string whole = tar({{"a", '0'}, {"b", '0'}, {"c", '0'}});
    const auto tree = read(whole.substr(0, 1024 + 600));
    ASSERT_TRUE(tree);
    EXPECT_FALSE(tree->problem.empty());
    EXPECT_TRUE(show(*tree).starts_with("a 3\n"));
}

TEST_F(Archives, StrangePathsStayInTheTree) {
    std::string deep;
    for (int i = 0; i < 1000; ++i) {
        deep += "d/";
    }
    const auto tree = read(zip({{"../../etc/x", 1}, {"a//b", 1}, {deep + "f", 1}, {"a", 7}}));
    ASSERT_TRUE(tree);
    EXPECT_TRUE(show(*tree).starts_with("../ 1\n ../ 1\n  etc/ 1\n   x 1\na/ "));
    EXPECT_LT(tree->nodes.size(), 300U);
}

TEST_F(Archives, OtherFilesAreNone) {
    EXPECT_EQ(read("").error(), ArchiveError::NoArchive);
    EXPECT_EQ(read("PK\3\4").error(), ArchiveError::NoArchive);
    EXPECT_EQ(read(std::string("\x1F\x8B\x08\0\0\0", 6)).error(), ArchiveError::NoArchive);
}

TEST_F(Archives, TheFirstBytesSayTheFormat) {
    EXPECT_EQ(archive_format(zip({{"a", 1}})), "zip");
    EXPECT_EQ(archive_format(tar({{"a", '0'}})), "tar");
    EXPECT_EQ(archive_format("7z\xBC\xAF\x27\x1C"), "7z");
    EXPECT_EQ(archive_format("PK is a word"), "");
    EXPECT_EQ(archive_format(""), "");
}
