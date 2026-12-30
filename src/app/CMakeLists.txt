# SPDX-FileCopyrightText: 2026 The Ord authors
# SPDX-License-Identifier: Apache-2.0
find_package(PkgConfig REQUIRED)
pkg_check_modules(StartupLibraries REQUIRED IMPORTED_TARGET egl fontconfig)
pkg_check_modules(WaylandClient REQUIRED IMPORTED_TARGET wayland-client)
pkg_get_variable(WAYLAND_PROTOCOLS_DIR wayland-protocols pkgdatadir)
find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)


# Client code for the few Wayland requests that Qt has no API for.
add_library(ord_wayland_protocols STATIC)
foreach(protocol stable/xdg-shell/xdg-shell stable/presentation-time/presentation-time
        staging/ext-background-effect/ext-background-effect-v1)
    get_filename_component(name ${protocol} NAME)
    set(xml ${WAYLAND_PROTOCOLS_DIR}/${protocol}.xml)
    set(header ${CMAKE_CURRENT_BINARY_DIR}/protocols/${name}-client-protocol.h)
    set(code ${CMAKE_CURRENT_BINARY_DIR}/protocols/${name}-protocol.c)
    file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/protocols)
    add_custom_command(OUTPUT ${header}
        COMMAND ${WAYLAND_SCANNER} client-header ${xml} ${header} DEPENDS ${xml} VERBATIM)
    add_custom_command(OUTPUT ${code}
        COMMAND ${WAYLAND_SCANNER} private-code ${xml} ${code} DEPENDS ${xml} VERBATIM)
    target_sources(ord_wayland_protocols PRIVATE ${header} ${code})
endforeach()
target_include_directories(ord_wayland_protocols SYSTEM PUBLIC ${CMAKE_CURRENT_BINARY_DIR}/protocols)
target_link_libraries(ord_wayland_protocols PUBLIC PkgConfig::WaylandClient)

qt_add_executable(ord main.cpp application.cpp application_session.cpp application.h commands.cpp commands.h
    desktop_actions.cpp desktop_actions.h     file_chooser.cpp file_chooser.h file_watch.cpp file_watch.h instance.cpp instance.h startup_trace.cpp startup_trace.h storage.h worker.cpp worker.h
    fuzzy.cpp fuzzy.h scene.cpp scene.h text_layouts.cpp text_layouts.h warm_up.cpp warm_up.h)
qt_add_qml_module(ord
    URI Ord
    NO_PLUGIN
    QML_FILES qml/Field.qml qml/FindBar.qml qml/BranchLabel.qml qml/BlameCard.qml qml/ChangePeek.qml qml/IconButton.qml qml/HelpWindow.qml qml/HexPage.qml qml/KeyCap.qml qml/LargeFilePage.qml qml/Main.qml
        qml/Pane.qml qml/ProblemBar.qml qml/PickerPanel.qml qml/RemotePanel.qml qml/PicturePage.qml qml/DrawingPage.qml qml/PageBar.qml qml/AnnotateBar.qml qml/NoteCard.qml qml/ArchivePage.qml qml/PanelNotice.qml qml/PdfPage.qml qml/PlayBar.qml qml/MediaPage.qml qml/MediaPlayerView.qml qml/MidiPage.qml qml/CertificatePage.qml qml/FactsTable.qml qml/FontPage.qml qml/ProgramPage.qml qml/RowList.qml qml/PreviewSwitch.qml qml/TablePage.qml qml/ReaderPage.qml qml/TableHeader.qml qml/FilterPanel.qml qml/PopupMenu.qml qml/QuestionSheet.qml qml/SaveButton.qml
        qml/PrivacyNotice.qml qml/PushButton.qml qml/Segments.qml qml/SettingRow.qml qml/SettingsGeneral.qml qml/SettingsShortcuts.qml qml/SettingsWindow.qml qml/DefaultApps.qml qml/SwitchButton.qml qml/ThemePicker.qml
        qml/ScrollMark.qml qml/ScrollThumb.qml qml/Speaker.qml qml/Sidebar.qml qml/NameField.qml qml/SplitGrip.qml qml/StartHint.qml qml/StatusBar.qml qml/StatusItem.qml
        qml/TabStrip.qml qml/Tip.qml qml/WindowButton.qml
    SOURCES document_remote.cpp workspace_remote.cpp remotes.cpp remotes.h remote_log.cpp remote_log.h media_viewer.cpp media_viewer.h midi_viewer.cpp midi_viewer.h office_viewer.cpp office_viewer.h archive_viewer.cpp archive_viewer.h certificate_viewer.cpp certificate_viewer.h font_viewer.cpp font_viewer.h pdf_viewer.cpp pdf_viewer.h pdf_view.cpp pdf_view_marks.cpp pdf_view.h pdf_marks.cpp pdf_marks.h pdf_text_look.cpp pdf_text_look.h facts.h program_viewer.cpp program_viewer.h background.h make_viewer.cpp make_viewer.h
        desktop_settings.cpp desktop_settings.h document.cpp document.h document_format.cpp
        editor_accessible.cpp editor_accessible.h editor_speech.cpp spoken.cpp spoken.h editor_folding.cpp editor_git.cpp editor_input.cpp editor_paint.cpp editor_view.cpp editor_view.h
        telemetry.cpp telemetry.h count_use.cpp count_use.h
        git_file.cpp git_file.h git_runner.cpp git_runner.h repository.cpp repository.h tree_watch.cpp tree_watch.h
        highlighter.cpp highlighter.h icon.cpp icon.h hex_view.cpp hex_view.h hex_viewer.cpp hex_viewer.h large_file.cpp large_file.h large_view.cpp large_view.h viewer.cpp viewer.h picker.cpp picker.h picture.cpp picture.h picture_viewer.cpp picture_viewer.h preview.cpp preview.h drawing_preview.cpp drawing_preview.h table_preview.cpp table_preview.h table_view.cpp table_view.h diagram_picture.cpp diagram_picture.h page_layout.cpp page_layout.h page_pictures.cpp page_pictures.h page_preview.cpp page_preview.h page_view.cpp page_view.h search.cpp search.h settings.cpp settings.h keymap.cpp keymap.h shortcut_list.cpp shortcut_list.h theme_swatch.cpp theme_swatch.h default_app_list.cpp default_app_list.h theme.cpp theme.h palettes.h
        workspace.cpp workspace_folder.cpp workspace_split.cpp side.h workspace.h file_icon.cpp file_icon.h folder_model.cpp folder_model.h
        help.cpp help.h window_blur.cpp window_blur.h window_shadow.cpp window_shadow.h window_frame.cpp window_frame.h)
qt_add_resources(ord fonts PREFIX /fonts BASE ${PROJECT_SOURCE_DIR}/assets/fonts
    FILES ${PROJECT_SOURCE_DIR}/assets/fonts/Nunito.ttf)
# For the window when the icon is not installed.
qt_add_resources(ord icon PREFIX /icon BASE ${PROJECT_SOURCE_DIR}/assets/desktop
    FILES ${PROJECT_SOURCE_DIR}/assets/desktop/ord.svg)
# The help. It is small, and the pictures load only when they show.
file(GLOB help_files CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/docs/help/*.md ${PROJECT_SOURCE_DIR}/docs/help/*.jpg)
set_source_files_properties(${PROJECT_SOURCE_DIR}/docs/privacy.md PROPERTIES QT_RESOURCE_ALIAS 30-privacy.md)
qt_add_resources(ord privacy PREFIX /help FILES ${PROJECT_SOURCE_DIR}/docs/privacy.md)
qt_add_resources(ord help PREFIX /help BASE ${PROJECT_SOURCE_DIR}/docs/help FILES ${help_files})
target_include_directories(ord PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(ord PRIVATE ORD_VERSION="${PROJECT_VERSION}"
    QT_NO_CAST_FROM_ASCII QT_NO_CAST_TO_ASCII QT_NO_KEYWORDS
    QT_DISABLE_DEPRECATED_UP_TO=0x060C00)
target_link_libraries(ord PRIVATE
    ord_core ord_options ord_wayland_protocols PkgConfig::StartupLibraries
    Qt6::DBus Qt6::Gui Qt6::GuiPrivate Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::WaylandClientPrivate)

if(ORD_VAKA_KEY)
    target_sources(ord PRIVATE vaka_sender.cpp vaka_sender.h)
    add_dependencies(ord ord-send)
    target_compile_definitions(ord PRIVATE ORD_VAKA_KEY="${ORD_VAKA_KEY}" ORD_PACKAGE="${ORD_PACKAGE}"
        ORD_VAKA_ENDPOINT="${ORD_VAKA_ENDPOINT}" ORD_VAKA_ENVIRONMENT="${ORD_VAKA_ENVIRONMENT}")
endif()
if(ORD_BENCH_HOOKS)
    target_sources(ord PRIVATE bench_driver.cpp bench_driver.h script_driver.cpp script_driver.h)
    target_compile_definitions(ord PRIVATE ORD_BENCH_HOOKS)
endif()

install(TARGETS ord RUNTIME)
