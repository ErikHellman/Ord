// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/pdf_file.h"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <memory>
#include <stop_token>
#include <string>
#include <vector>

namespace ord {

// A PDF, through PDFium. Lengths are in points, and y goes down from the top of a page. All calls
// wait for each other, because PDFium does one thing at a time. So call from a background thread.
class Pdf {
public:
    enum class Error : std::uint8_t { NoLibrary, NeedsPassword, Damaged };
    struct Size {
        float width = 0;
        float height = 0;
    };
    struct Rect {
        float left = 0, top = 0, right = 0, bottom = 0;
        bool contains(float x, float y) const {
            return x >= left && x < right && y >= top && y < bottom;
        }
        bool isEmpty() const { return right <= left || bottom <= top; }
    };
    struct Link {
        Rect area;
        std::string target; // an address or a file, or nothing if it goes to a page
        int page = -1;
        float top = 0; // in that page
    };
    // The characters of a page with their places
    struct Text {
        std::string text;                  // UTF-8
        std::vector<std::uint32_t> begins; // of each character in the text
        std::vector<Rect> areas;           // of each character. Empty for one that is not drawn.
        std::vector<Link> links;
    };
    struct Image {
        int width = 0;
        int height = 0;
        std::vector<std::uint8_t> pixels; // BGRA, without transparent ones
    };

    // Where the library is, if it is not one of the system
    static void set_library(std::filesystem::path file);
    static std::expected<std::shared_ptr<Pdf>, Error> open(const std::filesystem::path& file,
                                                           const std::string& password = {});
    // A file in memory with a change that is not saved
    static std::expected<std::shared_ptr<Pdf>, Error> open(std::shared_ptr<const std::string> bytes,
                                                           PdfFile::Update change);
    // Writes the whole file again, which repairs a damaged one, and without a password. Empty if
    // that fails.
    std::string rewritten();
    ~Pdf();
    Pdf(const Pdf&) = delete;
    Pdf& operator=(const Pdf&) = delete;

    const std::vector<Size>& pages() const { return pages_; }
    bool may_copy() const { return may_copy_; }

    // A part of a page that is `scale` pixels for each point. Nothing if it was stopped.
    Image render(int page, double scale, int x, int y, int width, int height,
                 const std::stop_token& stop = {});
    std::shared_ptr<const Text> text(int page);

private:
    struct Parts;
    explicit Pdf(std::unique_ptr<Parts> parts);
    static std::expected<std::shared_ptr<Pdf>, Error> start(std::unique_ptr<Parts> parts,
                                                            const std::string& password);
    std::unique_ptr<Parts> parts_;
    std::vector<Size> pages_;
    bool may_copy_ = true;
};

} // namespace ord
