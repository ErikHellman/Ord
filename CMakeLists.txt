# SPDX-FileCopyrightText: 2026 The Ord authors
# SPDX-License-Identifier: Apache-2.0
cmake_minimum_required(VERSION 4.2)
project(ord VERSION 0.6.0 LANGUAGES C CXX DESCRIPTION "A beautiful and fast text editor for Linux"
    HOMEPAGE_URL "https://github.com/ErikHellman/Ord")

option(ORD_WERROR "Treat warnings as errors" ON)
option(ORD_BENCH_HOOKS "Build the benchmark driver into ord (inactive unless ORD_BENCH is set)" ON)
option(ORD_FUZZ "Build the fuzz tests (Clang only)" OFF)
# Only the packages of the project have a key, so that they can send crash reports and usage counts.
# A build without it, or without a server, has no code for that. See docs/privacy.md.
set(ORD_VAKA_KEY "" CACHE STRING "The key for Vaka, or empty")
set(ORD_VAKA_ENDPOINT "" CACHE STRING "The address of the server of Vaka, or empty")
set(ORD_VAKA_ENVIRONMENT "development" CACHE STRING "production, development or debug")
if(NOT ORD_VAKA_KEY OR NOT ORD_VAKA_ENDPOINT)
    if(ORD_VAKA_KEY OR ORD_VAKA_ENDPOINT)
        message(WARNING "Without both ORD_VAKA_KEY and ORD_VAKA_ENDPOINT, Ord cannot send crash reports.")
    endif()
    set(ORD_VAKA_KEY "") # Everything below asks only for the key.
endif()
set(ORD_PACKAGE "other" CACHE STRING "arch, fedora or ubuntu for a package")
set(ORD_SANITIZE "" CACHE STRING "Value for -fsanitize=, for example address,undefined")

set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

include(CTest)
include(GNUInstallDirs)
set(ORD_GRAMMAR_FOLDER ${PROJECT_BINARY_DIR}/lib/ord/grammars)
include(cmake/OrdCompileOptions.cmake)

# For PDFs. tools/get-pdfium gets it. Ord loads it at the first PDF, and works without it.
set(ORD_PDFIUM ${PROJECT_SOURCE_DIR}/third_party/pdfium/lib/libpdfium.so CACHE FILEPATH
    "The library of PDFium that comes with Ord, or empty")
if(EXISTS "${ORD_PDFIUM}")
    configure_file(${ORD_PDFIUM} ${PROJECT_BINARY_DIR}/lib/ord/libpdfium.so COPYONLY)
    install(PROGRAMS ${ORD_PDFIUM} DESTINATION ${CMAKE_INSTALL_LIBDIR}/ord)
    install(DIRECTORY third_party/pdfium/licenses/
        DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/ord/pdfium)
elseif(ORD_PDFIUM)
    message(WARNING "Without ${ORD_PDFIUM}, Ord shows no PDFs. Run tools/get-pdfium.")
endif()

set(QT_NO_PRIVATE_MODULE_WARNING ON)
find_package(Qt6 6.12 REQUIRED COMPONENTS Core DBus Gui GuiPrivate Network Qml Quick QuickPrivate
    WaylandClient WaylandClientPrivate)
qt_standard_project_setup(REQUIRES 6.12)

add_subdirectory(third_party/grammars)
add_subdirectory(src/core)
add_subdirectory(src/office)
add_subdirectory(src/askpass)
if(ORD_VAKA_KEY)
    add_subdirectory(src/send)
endif()
add_subdirectory(src/app)
install(FILES assets/desktop/ord.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES assets/desktop/ord.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES assets/desktop/ord-symbolic.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/symbolic/apps)
install(FILES assets/desktop/ord.metainfo.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
install(FILES LICENSE assets/fonts/Nunito-OFL.txt third_party/grammars/README.md
    DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/ord)

if(ORD_FUZZ)
    add_subdirectory(tests/fuzz)
elseif(BUILD_TESTING)
    add_subdirectory(tests)
endif()
