# SPDX-FileCopyrightText: 2026 The Ord authors
# SPDX-License-Identifier: Apache-2.0

# One program for each reader of unknown files. They need Clang and the preset "fuzz".
add_custom_target(all_fuzz_tests)
foreach(name archive calendar crash csv diagram edit editorconfig encoding folding font format git hex html large_text
             mail markdown midi sftp pdf pdf_annotations picture program rtf search state syntax)
    add_executable(fuzz_${name} ${name}_fuzz.cpp fuzz.h page_check.h)
    target_compile_definitions(fuzz_${name} PRIVATE ORD_GRAMMAR_FOLDER="${ORD_GRAMMAR_FOLDER}"
        ORD_PDFIUM="${ORD_PDFIUM}")
    target_link_libraries(fuzz_${name} PRIVATE ord_core ord_options)
    target_link_options(fuzz_${name} PRIVATE -fsanitize=fuzzer)
    add_dependencies(all_fuzz_tests fuzz_${name})
endforeach()
