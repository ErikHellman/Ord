# SPDX-FileCopyrightText: 2026 The Ord authors
# SPDX-License-Identifier: Apache-2.0
cmake_minimum_required(VERSION 4.4)
project(ord VERSION 0.0.1 LANGUAGES C CXX DESCRIPTION "A beautiful and fast text editor for Linux")

option(ORD_WERROR "Treat warnings as errors" ON)
option(ORD_BENCH_HOOKS "Build the benchmark driver into ord (inactive unless ORD_BENCH is set)" ON)
set(ORD_SANITIZE "" CACHE STRING "Value for -fsanitize=, for example address,undefined")

set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

include(CTest)
set(ORD_GRAMMAR_FOLDER ${PROJECT_BINARY_DIR}/lib/ord/grammars)
include(cmake/OrdCompileOptions.cmake)

set(QT_NO_PRIVATE_MODULE_WARNING ON)
find_package(Qt6 6.12 REQUIRED COMPONENTS Core DBus Gui GuiPrivate Qml Quick
    WaylandClient WaylandClientPrivate)
qt_standard_project_setup(REQUIRES 6.12)

add_subdirectory(third_party/grammars)
add_subdirectory(src/core)
add_subdirectory(src/app)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
