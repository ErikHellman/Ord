# SPDX-FileCopyrightText: 2026 The Ord authors
# SPDX-License-Identifier: Apache-2.0
find_package(GTest REQUIRED)
include(GoogleTest)

add_executable(ord_core_tests file_test.cpp text_test.cpp text_buffer_test.cpp utf8_test.cpp)
target_link_libraries(ord_core_tests PRIVATE ord_core ord_options GTest::gtest_main)
gtest_discover_tests(ord_core_tests)

# The editor view without QML, on the offscreen platform.
qt_add_executable(ord_view_tests desktop_settings_test.cpp editor_view_test.cpp
    ${PROJECT_SOURCE_DIR}/src/app/desktop_settings.cpp ${PROJECT_SOURCE_DIR}/src/app/desktop_settings.h
    ${PROJECT_SOURCE_DIR}/src/app/editor_view.cpp ${PROJECT_SOURCE_DIR}/src/app/editor_view.h
    ${PROJECT_SOURCE_DIR}/src/app/startup_trace.cpp)
target_include_directories(ord_view_tests PRIVATE ${PROJECT_SOURCE_DIR}/src/app)
target_link_libraries(ord_view_tests PRIVATE ord_core ord_options GTest::gtest Qt6::DBus Qt6::Quick)
gtest_discover_tests(ord_view_tests DISCOVERY_MODE PRE_TEST PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
