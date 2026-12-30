# SPDX-FileCopyrightText: 2026 The Ord authors
# SPDX-License-Identifier: Apache-2.0
find_package(PkgConfig REQUIRED)
pkg_check_modules(PCRE2 REQUIRED IMPORTED_TARGET libpcre2-8>=10.40)

# The editor core. Must not depend on Qt.
add_library(ord_core STATIC
    edit_commands.cpp edit_commands.h
    encoding.cpp encoding.h
    file.cpp file.h
    indentation.cpp indentation.h
    language.cpp language.h
    recovery.cpp recovery.h
    search.cpp search.h
    text.cpp text.h
    text_buffer.cpp text_buffer.h
    utf8.cpp utf8.h)
target_include_directories(ord_core PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(ord_core PRIVATE ord_options PkgConfig::PCRE2)
