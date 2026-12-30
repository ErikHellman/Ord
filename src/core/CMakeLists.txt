# SPDX-FileCopyrightText: 2026 The Ord authors
# SPDX-License-Identifier: Apache-2.0
find_package(PkgConfig REQUIRED)
pkg_check_modules(PCRE2 REQUIRED IMPORTED_TARGET libpcre2-8>=10.40)
pkg_check_modules(TreeSitter REQUIRED IMPORTED_TARGET tree-sitter>=0.25)
# Only their headers. They load at the first archive or font.
pkg_check_modules(Archive REQUIRED libarchive>=3.6)
pkg_check_modules(Freetype REQUIRED freetype2)
pkg_check_modules(Harfbuzz REQUIRED harfbuzz)
find_package(ZLIB REQUIRED)
pkg_check_modules(Md4c REQUIRED IMPORTED_TARGET md4c>=0.5)

# The editor core. Must not depend on Qt.
add_library(ord_core STATIC
    archive.cpp archive.h library.cpp library.h
    brackets.cpp brackets.h
    command_line.cpp command_line.h
    edit_commands.cpp edit_commands.h
    default_apps.cpp default_apps.h
    encoding.cpp encoding.h
    file.cpp file.h font.cpp font.h
    fields.h folder.cpp folder.h git.cpp git.h line_diff.cpp line_diff.h folding.cpp folding.h
    format/format.cpp format/format.h format/json.cpp format/problem.h format/rules.cpp
    format/toml.cpp format/tree.cpp format/tree.h format/xml.cpp format/yaml.cpp format/yaml.h
    format/yaml_writer.cpp
    calendar.cpp calendar.h charset.cpp charset.h csv.cpp csv.h mail.cpp mail.h moment.cpp moment.h
    rtf.cpp rtf.h html.cpp html.h markdown.cpp markdown.h page.cpp page.h
    diagram/charts.cpp diagram/classes.cpp diagram/diagram.h diagram/flowchart.cpp diagram/graph.cpp
    diagram/graph.h diagram/parts.cpp diagram/parts.h diagram/sequence.cpp diagram/states.cpp
    hex_file.cpp hex_file.h file_kind.cpp file_kind.h animated_png.cpp animated_png.h
    indentation.cpp indentation.h
    large_text.cpp large_text.h
    midi.cpp midi.h office.cpp office.h pdf.cpp pdf.h pdf_annotations.cpp pdf_annotations.h pdf_file.cpp pdf_file.h
    piped_input.cpp piped_input.h
    program/elf.cpp program/mach.cpp program/pe.cpp program/program.cpp program/program.h
    program/reader.h
    language.cpp language.h
    lexer.cpp lexer.h
    markdown_edit.cpp markdown_edit.h
    crash_guard.cpp crash_guard.h crash_report.cpp crash_report.h json_out.cpp json_out.h usage.cpp usage.h vaka.cpp vaka.h
    places.cpp places.h
    remote_host.cpp remote_host.h remote_path.cpp remote_path.h sftp.cpp sftp.h ssh_question.cpp
    ssh_question.h session.cpp session.h recovery.cpp recovery.h
    search.cpp search.h
    syntax.cpp syntax.h
    text.cpp text.h
    text_buffer.cpp text_buffer.h
    utf16_index.cpp utf16_index.h
    utf8.cpp utf8.h)
target_include_directories(ord_core PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(ord_core PRIVATE ord_options PkgConfig::Md4c PkgConfig::PCRE2 PkgConfig::TreeSitter)
target_include_directories(ord_core SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party/pdfium/include ${Archive_INCLUDE_DIRS} ${Freetype_INCLUDE_DIRS}
    ${Harfbuzz_INCLUDE_DIRS})
target_link_libraries(ord_core PRIVATE ${CMAKE_DL_LIBS} ZLIB::ZLIB)
add_dependencies(ord_core ord_grammars)
