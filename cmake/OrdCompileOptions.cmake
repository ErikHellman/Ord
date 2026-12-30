# SPDX-FileCopyrightText: 2026 The Ord authors
# SPDX-License-Identifier: Apache-2.0

# Linked by every target of ours. Never applied to third-party code.
add_library(ord_options INTERFACE)

target_compile_options(ord_options INTERFACE
    -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Wold-style-cast
    -Wnon-virtual-dtor -Woverloaded-virtual -Wcast-align
    -Wimplicit-fallthrough -Wformat=2
    # Members that an initializer with names leaves out have a default.
    -Wno-missing-field-initializers
    $<$<CXX_COMPILER_ID:Clang>:-Wno-missing-designated-field-initializers>
    $<$<BOOL:${ORD_WERROR}>:-Werror>
    -fno-omit-frame-pointer -fvisibility=hidden)

# Checks in the standard library, in every configuration.
target_compile_definitions(ord_options INTERFACE _GLIBCXX_ASSERTIONS)

if(ORD_FUZZ)
    target_compile_options(ord_options INTERFACE -fsanitize=fuzzer-no-link)
endif()
if(ORD_SANITIZE)
    target_compile_options(ord_options INTERFACE -fsanitize=${ORD_SANITIZE} -fno-sanitize-recover=all)
    target_link_options(ord_options INTERFACE -fsanitize=${ORD_SANITIZE})
else()
    target_compile_options(ord_options INTERFACE
        -fstack-protector-strong -fstack-clash-protection -fcf-protection=full
        $<$<CONFIG:Release,RelWithDebInfo>:-U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=3>)
endif()
target_link_options(ord_options INTERFACE
    -Wl,-z,relro -Wl,-z,now -Wl,-z,noexecstack -Wl,--as-needed)
