// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <stop_token>
#include <string>
#include <string_view>

namespace ord {

// How the program ord-office ends
enum class OfficeResult : std::uint8_t { Done, Damaged, NeedsPassword, NoLibreOffice, Stopped };

// The app of an office document: "Word", "Excel" and so on. Empty if the name or the first bytes
// are of something else.
std::string_view office_app(const std::filesystem::path& file, std::string_view first);

// The folder with the libraries of LibreOffice, or nothing
std::filesystem::path find_libreoffice();

struct OfficeTools {
    std::filesystem::path program;     // ord-office
    std::filesystem::path libreoffice; // or empty, for the one that is installed
    std::filesystem::path profile;     // a folder for the settings of LibreOffice, only for Ord
};
void set_office_tools(OfficeTools tools);

// Gives a PDF of the document to `use`, and removes it after that. Takes some time.
OfficeResult with_pdf_of(const std::filesystem::path& document, const std::string& password,
                         const std::stop_token& stop,
                         const std::function<void(const std::filesystem::path& pdf)>& use);

// The file: address of an absolute path
std::string file_address(const std::filesystem::path& file);

} // namespace ord
