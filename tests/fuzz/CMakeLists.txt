# SPDX-FileCopyrightText: 2026 The Ord authors
# SPDX-License-Identifier: Apache-2.0

# One program for each reader of unknown files. They need Clang and the preset "fuzz".
foreach(name edit editorconfig encoding git search state syntax)
    add_executable(fuzz_${name} ${name}_fuzz.cpp fuzz.h)
    target_compile_definitions(fuzz_${name} PRIVATE ORD_GRAMMAR_FOLDER="${ORD_GRAMMAR_FOLDER}")
    target_link_libraries(fuzz_${name} PRIVATE ord_core ord_options)
    target_link_options(fuzz_${name} PRIVATE -fsanitize=fuzzer)
endforeach()
