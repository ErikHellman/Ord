# SPDX-FileCopyrightText: 2026 The Ord authors
# SPDX-License-Identifier: Apache-2.0
find_package(GTest REQUIRED)
include(GoogleTest)

add_executable(ord_core_tests encoding_test.cpp file_test.cpp recovery_test.cpp text_test.cpp text_buffer_test.cpp utf8_test.cpp)
target_link_libraries(ord_core_tests PRIVATE ord_core ord_options GTest::gtest_main)
gtest_discover_tests(ord_core_tests)

# The parts of the window without QML, on the offscreen platform.
set(app_sources desktop_settings document editor_view storage text_layouts)
list(TRANSFORM app_sources PREPEND ${PROJECT_SOURCE_DIR}/src/app/)
set(app_headers ${app_sources})
list(TRANSFORM app_sources APPEND .cpp)
list(TRANSFORM app_headers APPEND .h)
qt_add_executable(ord_view_tests desktop_settings_test.cpp document_test.cpp editor_view_test.cpp
    ${app_sources} ${app_headers}
    ${PROJECT_SOURCE_DIR}/src/app/editor_input.cpp ${PROJECT_SOURCE_DIR}/src/app/editor_paint.cpp
    ${PROJECT_SOURCE_DIR}/src/app/startup_trace.cpp)
target_include_directories(ord_view_tests PRIVATE ${PROJECT_SOURCE_DIR}/src/app)
target_link_libraries(ord_view_tests PRIVATE ord_core ord_options GTest::gtest Qt6::DBus Qt6::Quick)
gtest_discover_tests(ord_view_tests DISCOVERY_MODE PRE_TEST PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")

# The whole program: these keys must end it.
if(ORD_BENCH_HOOKS)
    foreach(keys ctrl+q ctrl+w)
        add_test(NAME Program.EndsWith_${keys} COMMAND ord ${PROJECT_SOURCE_DIR}/README.md)
        set_tests_properties(Program.EndsWith_${keys} PROPERTIES TIMEOUT 20 ENVIRONMENT
            "ORD_BENCH=${keys};QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
    endforeach()
endif()
