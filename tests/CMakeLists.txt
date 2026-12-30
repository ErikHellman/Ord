# SPDX-FileCopyrightText: 2026 The Ord authors
# SPDX-License-Identifier: Apache-2.0
find_package(GTest REQUIRED)
include(GoogleTest)

add_executable(ord_core_tests remote_host_test.cpp remote_path_test.cpp ssh_question_test.cpp command_line_test.cpp csv_test.cpp page_test.cpp archive_test.cpp program_test.cpp font_test.cpp pdf_annotations_test.cpp pdf_test.cpp office_test.cpp midi_test.cpp calendar_test.cpp mail_test.cpp rtf_test.cpp diagram_test.cpp default_apps_test.cpp edit_commands_test.cpp encoding_test.cpp file_test.cpp folder_test.cpp folding_test.cpp format_test.cpp large_text_test.cpp piped_input_test.cpp git_test.cpp file_kind_test.cpp hex_file_test.cpp line_diff_test.cpp session_test.cpp
    language_test.cpp places_test.cpp recovery_test.cpp search_test.cpp syntax_test.cpp text_test.cpp text_buffer_test.cpp
    crash_guard_test.cpp usage_test.cpp utf16_index_test.cpp vaka_test.cpp
    utf8_test.cpp)
target_compile_definitions(ord_core_tests PRIVATE ORD_GRAMMAR_FOLDER="${ORD_GRAMMAR_FOLDER}")
target_compile_definitions(ord_core_tests PRIVATE ORD_PDFIUM="${ORD_PDFIUM}" ORD_OFFICE="$<TARGET_FILE:ord-office>" ORD_ASKPASS="$<TARGET_FILE:ord-askpass>" ORD_SAMPLES="${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(ord_core_tests PRIVATE ord_core ord_options GTest::gtest_main)
# Each build has a folder of its own, so that the tests of several builds can run at a time.
# The tests never see the settings or the unsaved text of the user.
set(test_folder ${CMAKE_CURRENT_BINARY_DIR}/files)
file(MAKE_DIRECTORY ${test_folder})
set(private_folders "TEST_TMPDIR=${test_folder};XDG_STATE_HOME=${test_folder}/state;XDG_CONFIG_HOME=${test_folder}/config")
gtest_discover_tests(ord_core_tests PROPERTIES ENVIRONMENT "${private_folders}")

# The parts of the window without QML, on the offscreen platform.
set(app_sources count_use telemetry vaka_sender archive_viewer certificate_viewer font_viewer media_viewer midi_viewer office_viewer pdf_viewer pdf_view pdf_marks pdf_text_look program_viewer make_viewer commands desktop_actions desktop_settings document remotes remote_log editor_view file_chooser file_icon file_watch folder_model fuzzy git_file git_runner hex_view hex_viewer help highlighter instance large_file large_view picker picture picture_viewer preview drawing_preview table_preview table_view diagram_picture page_layout page_pictures page_preview page_view scene search settings keymap shortcut_list worker
    text_layouts theme repository tree_watch viewer workspace)
list(TRANSFORM app_sources PREPEND ${PROJECT_SOURCE_DIR}/src/app/)
set(app_headers ${app_sources})
list(TRANSFORM app_sources APPEND .cpp)
list(TRANSFORM app_headers APPEND .h)
qt_add_executable(ord_view_tests telemetry_test.cpp archive_viewer_test.cpp certificate_viewer_test.cpp font_viewer_test.cpp media_viewer_test.cpp secret_test.cpp pdf_view_test.cpp pdf_marks_test.cpp office_viewer_test.cpp midi_viewer_test.cpp program_viewer_test.cpp desktop_settings_test.cpp document_test.cpp editor_view_test.cpp
    remote_view_test.cpp find_test.cpp folder_model_test.cpp git_file_test.cpp hex_view_test.cpp help_test.cpp highlighter_test.cpp instance_test.cpp keymap_test.cpp large_view_test.cpp editor_accessible_test.cpp page_view_test.cpp picker_test.cpp picture_test.cpp preview_test.cpp theme_test.cpp workspace_test.cpp
    ${app_sources} ${app_headers}
    ${PROJECT_SOURCE_DIR}/src/app/document_format.cpp ${PROJECT_SOURCE_DIR}/src/app/pdf_view_marks.cpp ${PROJECT_SOURCE_DIR}/src/app/editor_accessible.cpp ${PROJECT_SOURCE_DIR}/src/app/editor_speech.cpp ${PROJECT_SOURCE_DIR}/src/app/spoken.cpp ${PROJECT_SOURCE_DIR}/src/app/editor_folding.cpp ${PROJECT_SOURCE_DIR}/src/app/editor_git.cpp ${PROJECT_SOURCE_DIR}/src/app/editor_input.cpp ${PROJECT_SOURCE_DIR}/src/app/side.h ${PROJECT_SOURCE_DIR}/src/app/workspace_split.cpp ${PROJECT_SOURCE_DIR}/src/app/workspace_folder.cpp ${PROJECT_SOURCE_DIR}/src/app/workspace_remote.cpp ${PROJECT_SOURCE_DIR}/src/app/document_remote.cpp ${PROJECT_SOURCE_DIR}/src/app/editor_paint.cpp
    ${PROJECT_SOURCE_DIR}/src/app/startup_trace.cpp ${PROJECT_SOURCE_DIR}/src/app/background.h)
file(GLOB help_files CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/docs/help/*.md ${PROJECT_SOURCE_DIR}/docs/help/*.jpg)
set_source_files_properties(${PROJECT_SOURCE_DIR}/docs/privacy.md PROPERTIES QT_RESOURCE_ALIAS 30-privacy.md)
qt_add_resources(ord_view_tests privacy PREFIX /help FILES ${PROJECT_SOURCE_DIR}/docs/privacy.md)
qt_add_resources(ord_view_tests help PREFIX /help BASE ${PROJECT_SOURCE_DIR}/docs/help FILES ${help_files})
target_compile_definitions(ord_view_tests PRIVATE ORD_PDFIUM="${ORD_PDFIUM}" ORD_OFFICE="$<TARGET_FILE:ord-office>" ORD_ASKPASS="$<TARGET_FILE:ord-askpass>" ORD_SEND="${PROJECT_BINARY_DIR}/lib/ord/ord-send" ORD_SAMPLES="${CMAKE_CURRENT_SOURCE_DIR}" ORD_GRAMMAR_FOLDER="${ORD_GRAMMAR_FOLDER}")
target_include_directories(ord_view_tests PRIVATE ${PROJECT_SOURCE_DIR}/src/app)
target_link_libraries(ord_view_tests PRIVATE ord_core ord_options GTest::gtest Qt6::DBus Qt6::GuiPrivate Qt6::Network Qt6::Quick Qt6::QuickPrivate)
gtest_discover_tests(ord_view_tests DISCOVERY_MODE PRE_TEST PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;${private_folders}")

# The file dialogs, against a portal of our own on a private bus.
find_program(DBUS_RUN_SESSION dbus-run-session)
if(DBUS_RUN_SESSION)
    qt_add_executable(ord_portal_tests portal_test.cpp
        ${PROJECT_SOURCE_DIR}/src/app/file_chooser.cpp ${PROJECT_SOURCE_DIR}/src/app/file_chooser.h)
    target_include_directories(ord_portal_tests PRIVATE ${PROJECT_SOURCE_DIR}/src/app)
    target_link_libraries(ord_portal_tests PRIVATE ord_options GTest::gtest Qt6::DBus Qt6::GuiPrivate)
    add_test(NAME Portal COMMAND ${DBUS_RUN_SESSION}
        --config-file=${CMAKE_CURRENT_SOURCE_DIR}/private-bus.conf -- $<TARGET_FILE:ord_portal_tests>)
    set_tests_properties(Portal PROPERTIES TIMEOUT 30 ENVIRONMENT
        "QT_QPA_PLATFORM=offscreen;WAYLAND_DISPLAY=;DISPLAY=;${private_folders}")
endif()

# The keyring of the desktop. A test in the list above would see that of the user, so it does nothing.
find_program(GNOME_KEYRING gnome-keyring-daemon)
if(DBUS_RUN_SESSION AND GNOME_KEYRING)
    add_test(NAME Keyring COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/secret_test.sh
        ${CMAKE_CURRENT_SOURCE_DIR}/private-bus.conf
        $<TARGET_FILE:ord_view_tests> --gtest_filter=DesktopSecrets.*)
    set_tests_properties(Keyring PROPERTIES TIMEOUT 40 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

# The whole program: these keys must end it.
if(ORD_BENCH_HOOKS)
    foreach(keys ctrl+q ctrl+w)
        add_test(NAME Program.EndsWith_${keys} COMMAND ord ${PROJECT_SOURCE_DIR}/README.md)
        set_tests_properties(Program.EndsWith_${keys} PROPERTIES TIMEOUT 20
            FAIL_REGULAR_EXPRESSION "qrc:/" # a message about our QML
            ENVIRONMENT "QT_FORCE_STDERR_LOGGING=1;ORD_BENCH=${keys};QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;${private_folders}")
    endforeach()
    # Steps through the interface. A message about our QML or a hang is a fault.
    foreach(script annotations help)
        add_test(NAME Program.Script_${script} COMMAND ord ${PROJECT_SOURCE_DIR}/tests/pdf/sample.pdf)
        set_tests_properties(Program.Script_${script} PROPERTIES TIMEOUT 40 FAIL_REGULAR_EXPRESSION "qrc:/"
            ENVIRONMENT "QT_FORCE_STDERR_LOGGING=1;ORD_SCRIPT=${CMAKE_CURRENT_SOURCE_DIR}/scripts/${script}.txt;QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;${private_folders}")
    endforeach()
endif()
# What the whole program sends to a server of the test
if(ORD_BENCH_HOOKS AND ORD_VAKA_KEY)
    qt_add_executable(ord_vaka_tests vaka_program_test.cpp vaka_server.h)
    target_compile_definitions(ord_vaka_tests PRIVATE ORD_PROGRAM="$<TARGET_FILE:ord>" ORD_SAMPLES="${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(ord_vaka_tests PRIVATE ord_core ord_options GTest::gtest Qt6::Network)
    add_dependencies(ord_vaka_tests ord)
    gtest_discover_tests(ord_vaka_tests DISCOVERY_MODE PRE_TEST PROPERTIES TIMEOUT 60)
endif()
if(ORD_VAKA_KEY)
    set(sends yes)
else()
    set(sends no)
endif()
add_test(NAME Program.CanSendOnlyWithAKey
    COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/key_test.sh $<TARGET_FILE:ord> ${PROJECT_BINARY_DIR}/lib/ord/ord-send ${sends})
add_test(NAME Program.IsOneForAllCommands
    COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/one_program_test.sh $<TARGET_FILE:ord>)
set_tests_properties(Program.IsOneForAllCommands PROPERTIES TIMEOUT 40)
