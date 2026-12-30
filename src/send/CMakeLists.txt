# SPDX-FileCopyrightText: 2026 The Ord authors
# SPDX-License-Identifier: Apache-2.0

# Sends one batch to Vaka. Ord starts it, so the memory for encryption goes away with it. A build
# without a key does not have it.
add_executable(ord-send main.cpp)
set_target_properties(ord-send PROPERTIES AUTOMOC OFF
    RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/lib/ord)
if(CMAKE_INSTALL_RPATH) # The Ubuntu package brings its own Qt.
    set_target_properties(ord-send PROPERTIES INSTALL_RPATH "$ORIGIN/qt/lib")
endif()
target_link_libraries(ord-send PRIVATE ord_options Qt6::Core Qt6::Network)
install(TARGETS ord-send RUNTIME DESTINATION ${CMAKE_INSTALL_LIBDIR}/ord)
