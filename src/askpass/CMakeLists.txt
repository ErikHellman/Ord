# SPDX-FileCopyrightText: 2026 The Ord authors
# SPDX-License-Identifier: Apache-2.0

# Brings the questions of ssh to Ord.
add_executable(ord-askpass main.cpp)
set_target_properties(ord-askpass PROPERTIES AUTOMOC OFF
    RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/lib/ord)
target_link_libraries(ord-askpass PRIVATE ord_core ord_options)
install(TARGETS ord-askpass RUNTIME DESTINATION ${CMAKE_INSTALL_LIBDIR}/ord)
