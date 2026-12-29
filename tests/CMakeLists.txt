# SPDX-FileCopyrightText: 2026 The Ord authors
# SPDX-License-Identifier: Apache-2.0
find_package(GTest REQUIRED)
include(GoogleTest)

add_executable(ord_core_tests file_test.cpp text_test.cpp text_buffer_test.cpp utf8_test.cpp)
target_link_libraries(ord_core_tests PRIVATE ord_core ord_options GTest::gtest_main)
gtest_discover_tests(ord_core_tests)
