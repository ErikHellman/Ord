# SPDX-FileCopyrightText: 2026 The Ord authors
# SPDX-License-Identifier: Apache-2.0

# Makes PDFs of office documents. Ord starts it.
add_executable(ord-office main.cpp)
set_target_properties(ord-office PROPERTIES AUTOMOC OFF
    RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/lib/ord)
target_link_libraries(ord-office PRIVATE ord_core ord_options)
install(TARGETS ord-office RUNTIME DESTINATION ${CMAKE_INSTALL_LIBDIR}/ord)
