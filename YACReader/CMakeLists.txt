# YACReader - Comic Viewer

# OCR worker and the shared OCR plumbing used by the reader in later phases.
add_subdirectory(ocr)

# Removing pages from a copy of a comic (mark mode and its writer).
add_subdirectory(page_edit)

# --- YACReader GUI (object library, linked by the app and by the window tests) ---
add_library(yacreader_gui OBJECT
    book_fold_shadow.h
    book_fold_shadow.cpp
    comic_page_label.h
    comic_page_label.cpp
    configuration.h
    configuration.cpp
    feature_guide.h
    feature_guide.cpp
    goto_dialog.h
    goto_dialog.cpp
    history_panel.h
    history_panel.cpp
    magnifying_glass.h
    magnifying_glass.cpp
    panels/floating_panel.h
    panels/floating_panel.cpp
    panels/panel_layout_store.h
    panels/panel_layout_store.cpp
    panels/tool_drag_controller.h
    panels/tool_drag_controller.cpp
    panels/tool_panel.h
    panels/tool_panel.cpp
    panels/tool_section.h
    panels/tool_section.cpp
    main_window_viewer.h
    main_window_viewer.cpp
    continuous_page_widget.h
    continuous_page_widget.cpp
    continuous_page_provider.h
    continuous_page_provider.cpp
    continuous_view_model.h
    continuous_view_model.cpp
    double_page_layout.h
    double_page_layout.cpp
    mouse_handler.h
    mouse_handler.cpp
    page_edit/mark_badge_widget.h
    page_edit/mark_badge_widget.cpp
    page_edit/cut_colors.h
    page_ops/page_transform_store.h
    page_ops/page_transform_store.cpp
    viewer.h
    viewer.cpp
    options_dialog.h
    options_dialog.cpp
    bookmarks_dialog.h
    bookmarks_dialog.cpp
    compare/compare_controller.h
    compare/compare_controller.cpp
    compare/compare_frame_overlay.h
    compare/compare_frame_overlay.cpp
    compare/compare_pane_overlay.h
    compare/compare_pane_overlay.cpp
    compare/compare_session.h
    compare/compare_session.cpp
    compare/compare_tools_panel.h
    compare/compare_tools_panel.cpp
    compare/dupl/dupl_comparer.h
    compare/dupl/dupl_comparer.cpp
    compare/dupl/dupl_analyzer.h
    compare/dupl/dupl_analyzer.cpp
    compare/dupl/dupl_comic_page_source.h
    compare/dupl/dupl_comic_page_source.cpp
    compare/dupl/dupl_feature.h
    compare/dupl/dupl_feature.cpp
    compare/dupl/dupl_difference.h
    compare/dupl/dupl_difference.cpp
    compare/dupl/dupl_matcher.h
    compare/dupl/dupl_matcher.cpp
    compare/dupl/dupl_merge.h
    compare/dupl/dupl_merge.cpp
    compare/dupl/dupl_export.h
    compare/dupl/dupl_export.cpp
    compare/dupl/dupl_export_settings.h
    compare/dupl/dupl_export_settings.cpp
    compare/dupl/dupl_export_dialog.h
    compare/dupl/dupl_export_dialog.cpp
    compare/dupl/dupl_export_plan.h
    compare/dupl/dupl_export_plan.cpp
    compare/dupl/dupl_merge_preview.h
    compare/dupl/dupl_merge_preview.cpp
    compare/dupl/dupl_settings.h
    compare/dupl/dupl_settings.cpp
    compare/dupl/dupl_settings_dialog.h
    compare/dupl/dupl_settings_dialog.cpp
    compare/dupl/dupl_overlay.h
    compare/dupl/dupl_overlay.cpp
    compare/dupl/dupl_panel_section.h
    compare/dupl/dupl_panel_section.cpp
    compare/dupl/dupl_results_model.h
    compare/dupl/dupl_results_model.cpp
    compare/dupl/dupl_results_view.h
    compare/dupl/dupl_results_view.cpp
    compare/dupl/dupl_session.h
    compare/dupl/dupl_session.cpp
    compare/dupl/dupl_session_store.h
    compare/dupl/dupl_session_store.cpp
    compare/dupl/dupl_snapshot_page_source.h
    compare/dupl/dupl_snapshot_page_source.cpp
    render.h
    render.cpp
    ocr/ocr_selection_overlay.h
    ocr/ocr_selection_overlay.cpp
    ocr/ocr_panel.h
    ocr/ocr_panel.cpp
    ocr/ocr_save_confirm_dialog.h
    ocr/ocr_save_confirm_dialog.cpp
    ocr/ocr_save_result_popup.h
    ocr/ocr_save_result_popup.cpp
    page_edit/save_edited_copy_dialog.h
    page_edit/save_edited_copy_dialog.cpp
    page_edit/saved_copy_result_dialog.h
    page_edit/saved_copy_result_dialog.cpp
    page_edit/cut_flow_panel.h
    page_edit/cut_flow_panel.cpp
    page_edit/cut_segment_panel.h
    page_edit/cut_segment_panel.cpp
    page_edit/preview_cut_panel.h
    page_edit/preview_cut_panel.cpp
    page_edit/preview_rule_dialog.h
    page_edit/preview_rule_dialog.cpp
    page_edit/pair_compare_window.h
    page_edit/pair_compare_window.cpp
    page_edit/pair_page_reader.h
    page_edit/pair_page_reader.cpp
    page_edit/pair_page_view.h
    page_edit/pair_page_view.cpp
    ocr/ocr_controller.h
    ocr/ocr_controller.cpp
    ocr/ocr_note_provider.h
    ocr/ocr_note_provider.cpp
    spread_join/spread_detector.h
    spread_join/spread_detector.cpp
    spread_join/spread_scanner.h
    spread_join/spread_scanner.cpp
    spread_join/spread_compose.h
    spread_join/spread_compose.cpp
    spread_join/spread_override_store.h
    spread_join/spread_override_store.cpp
    spread_join/spread_state.h
    spread_join/spread_state.cpp
    spread_join/spread_state_store.h
    spread_join/spread_state_store.cpp
    spread_join/spread_storage.h
    spread_join/spread_scan_panel.h
    spread_join/spread_scan_panel.cpp
    webtoon/webtoon_detector.h
    webtoon/webtoon_detector.cpp
    webtoon/webtoon_slicer.h
    webtoon/webtoon_slicer.cpp
    webtoon/webtoon_scanner.h
    webtoon/webtoon_scanner.cpp
    webtoon/webtoon_cache.h
    webtoon/webtoon_cache.cpp
    webtoon/webtoon_measurement_log.h
    webtoon/webtoon_measurement_log.cpp
    webtoon/webtoon_state.h
    webtoon/webtoon_state.cpp
    webtoon/webtoon_transform.h
    webtoon/webtoon_background.h
    webtoon/webtoon_background.cpp
    webtoon/webtoon_store.h
    webtoon/webtoon_store.cpp
    webtoon/webtoon_sidecar.h
    webtoon/webtoon_sidecar.cpp
    webtoon/webtoon_goto_dialog.h
    webtoon/webtoon_goto_dialog.cpp
    webtoon/webtoon_background_dialog.h
    webtoon/webtoon_background_dialog.cpp
    webtoon/webtoon_tools.h
    webtoon/webtoon_tools.cpp
    webtoon/webtoon_wait.h
    webtoon/webtoon_wait.cpp
    webtoon/webtoon_user_layer.h
    webtoon/webtoon_user_layer.cpp
    webtoon/webtoon_region_model.h
    webtoon/webtoon_region_model.cpp
    webtoon/webtoon_edit_history.h
    webtoon/webtoon_edit_history.cpp
    webtoon/webtoon_cut_overlay.h
    webtoon/webtoon_cut_overlay.cpp
    webtoon/webtoon_menu_context.h
    webtoon/webtoon_source_map.h
    webtoon/webtoon_source_map.cpp
    webtoon/webtoon_dialogue_provider.h
    webtoon/webtoon_slice_image.h
    webtoon/webtoon_slice_image.cpp
    ocr/ocr_note_layout.h
    ocr/ocr_note_layout.cpp
    ocr/ocr_note_panel.h
    ocr/ocr_note_panel.cpp
    translator.h
    translator.cpp
    goto_flow_widget.h
    goto_flow_widget.cpp
    page_label_widget.h
    page_label_widget.cpp
    goto_flow_toolbar.h
    goto_flow_toolbar.cpp
    width_slider.h
    width_slider.cpp
    notifications_label_widget.h
    notifications_label_widget.cpp
    yacreader_local_client.h
    yacreader_local_client.cpp
    # App-specific themes + shared theme_manager (depends on app theme.h)
    themes/theme.h
    themes/theme_factory.h
    themes/theme_factory.cpp
    ${PROJECT_SOURCE_DIR}/common/themes/theme_manager.h
    ${PROJECT_SOURCE_DIR}/common/themes/theme_manager.cpp
)
yacreader_apply_build_options(yacreader_gui)

# --- YACReader executable ---
# main.cpp only: the viewer is compiled once, in yacreader_gui, and the window tests link
# the same objects instead of a second copy of the sources.
qt_add_executable(YACReader WIN32 main.cpp)
yacreader_apply_build_options(YACReader)

target_include_directories(yacreader_gui PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/themes
)

# PUBLIC: main.cpp and the window tests compile against the same defines.
target_compile_definitions(yacreader_gui PUBLIC YACREADER)

# Resources
set(yacreader_image_files
    ${PROJECT_SOURCE_DIR}/images/icon-new.svg
    ${PROJECT_SOURCE_DIR}/images/goto.svg
    ${PROJECT_SOURCE_DIR}/images/find_folder.svg
    ${PROJECT_SOURCE_DIR}/images/flow1.png
    ${PROJECT_SOURCE_DIR}/images/flow2.png
    ${PROJECT_SOURCE_DIR}/images/flow3.png
    ${PROJECT_SOURCE_DIR}/images/flow4.png
    ${PROJECT_SOURCE_DIR}/images/flow5.png
    ${PROJECT_SOURCE_DIR}/images/notCover.png
    ${PROJECT_SOURCE_DIR}/images/close.svg
    ${PROJECT_SOURCE_DIR}/images/centerFlow.svg
    ${PROJECT_SOURCE_DIR}/images/gotoFlow.svg
    ${PROJECT_SOURCE_DIR}/images/defaultCover.png
    ${PROJECT_SOURCE_DIR}/images/translator/close.svg
    ${PROJECT_SOURCE_DIR}/images/translator/dropDownArrow.svg
    ${PROJECT_SOURCE_DIR}/images/translator/fromTo.svg
    ${PROJECT_SOURCE_DIR}/images/translator/speaker.svg
    ${PROJECT_SOURCE_DIR}/images/translator/translatorSearch.svg
    ${PROJECT_SOURCE_DIR}/images/shortcuts/clear_shortcut.svg
    ${PROJECT_SOURCE_DIR}/images/shortcuts/accept_shortcut.svg
    ${PROJECT_SOURCE_DIR}/images/shortcuts/shortcuts_group_comics.svg
    ${PROJECT_SOURCE_DIR}/images/shortcuts/shortcuts_group_folders.svg
    ${PROJECT_SOURCE_DIR}/images/shortcuts/shortcuts_group_general.svg
    ${PROJECT_SOURCE_DIR}/images/shortcuts/shortcuts_group_libraries.svg
    ${PROJECT_SOURCE_DIR}/images/shortcuts/shortcuts_group_mglass.svg
    ${PROJECT_SOURCE_DIR}/images/shortcuts/shortcuts_group_page.svg
    ${PROJECT_SOURCE_DIR}/images/shortcuts/shortcuts_group_reading.svg
    ${PROJECT_SOURCE_DIR}/images/shortcuts/shortcuts_group_visualization.svg
    ${PROJECT_SOURCE_DIR}/images/custom_dialog/custom_close_button.svg
    ${PROJECT_SOURCE_DIR}/images/whats_new/whatsnew_header.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/bookmark.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/close.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/doublePage.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/doubleMangaPage.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/fitToPage.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/flow.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/full.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/goto.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/help.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/info.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/magnifyingGlass.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/next.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/open.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/openFolder.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/openNext.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/openPrevious.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/options.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/previous.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/rotateL.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/rotateR.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/save.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/extract.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/shortcuts.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/showBookmarks.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/toHeight.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/toContinuousScroll.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/toWidth.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/translator.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/zoom.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/bookmark_18x18.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/close_18x18.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/doublePage_18x18.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/doubleMangaPage_18x18.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/fitToPage_18x18.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/flow_18x18.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/full_18x18.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/goto_18x18.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/help_18x18.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/info_18x18.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/magnifyingGlass_18x18.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/next_18x18.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/open_18x18.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/openFolder_18x18.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/openNext_18x18.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/openPrevious_18x18.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/options_18x18.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/previous_18x18.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/rotateL_18x18.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/rotateR_18x18.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/save_18x18.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/extract_18x18.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/shortcuts_18x18.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/showBookmarks_18x18.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/toHeight_18x18.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/toContinuousScroll_18x18.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/toWidth_18x18.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/translator_18x18.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/zoom_18x18.svg
    ${PROJECT_SOURCE_DIR}/images/viewer_toolbar/menuArrow.svg
)
set(yacreader_file_files
    ${PROJECT_SOURCE_DIR}/files/about.html
    ${PROJECT_SOURCE_DIR}/files/about_zh_CN.html
    ${PROJECT_SOURCE_DIR}/files/about_zh_TW.html
    ${PROJECT_SOURCE_DIR}/files/helpYACReader.html
    ${PROJECT_SOURCE_DIR}/files/helpYACReader_zh_CN.html
    ${PROJECT_SOURCE_DIR}/files/helpYACReader_zh_TW.html
    ${PROJECT_SOURCE_DIR}/files/shortcuts.html
)
set(yacreader_file_files_es
    ${PROJECT_SOURCE_DIR}/files/about_es_ES.html
    ${PROJECT_SOURCE_DIR}/files/helpYACReader_es_ES.html
)
set_source_files_properties(
    ${PROJECT_SOURCE_DIR}/files/about_es_ES.html
    PROPERTIES QT_RESOURCE_ALIAS "about.html"
)
set_source_files_properties(
    ${PROJECT_SOURCE_DIR}/files/helpYACReader_es_ES.html
    PROPERTIES QT_RESOURCE_ALIAS "helpYACReader.html"
)
set(yacreader_theme_files
    ${CMAKE_CURRENT_SOURCE_DIR}/themes/builtin_classic.json
    ${CMAKE_CURRENT_SOURCE_DIR}/themes/builtin_light.json
    ${CMAKE_CURRENT_SOURCE_DIR}/themes/builtin_light1.json
    ${CMAKE_CURRENT_SOURCE_DIR}/themes/builtin_light2.json
    ${CMAKE_CURRENT_SOURCE_DIR}/themes/builtin_light3.json
    ${CMAKE_CURRENT_SOURCE_DIR}/themes/builtin_light4.json
    ${CMAKE_CURRENT_SOURCE_DIR}/themes/builtin_light5.json
    ${CMAKE_CURRENT_SOURCE_DIR}/themes/builtin_dark.json
    ${CMAKE_CURRENT_SOURCE_DIR}/themes/builtin_dark1.json
    ${CMAKE_CURRENT_SOURCE_DIR}/themes/builtin_dark2.json
    ${CMAKE_CURRENT_SOURCE_DIR}/themes/builtin_dark3.json
    ${CMAKE_CURRENT_SOURCE_DIR}/themes/builtin_dark4.json
)
set(yacreader_common_theme_image_files
    ${PROJECT_SOURCE_DIR}/images/appearance_config/theme-mode-system.svg
    ${PROJECT_SOURCE_DIR}/images/appearance_config/theme-mode-light.svg
    ${PROJECT_SOURCE_DIR}/images/appearance_config/theme-mode-dark.svg
    ${PROJECT_SOURCE_DIR}/images/appearance_config/theme-mode-custom.svg
)

qt_add_resources(yacreader_gui "yacreader_images"
    PREFIX "/"
    BASE "${PROJECT_SOURCE_DIR}"
    FILES
        ${yacreader_image_files}
)
qt_add_resources(yacreader_gui "yacreader_files"
    PREFIX "/files"
    BASE "${PROJECT_SOURCE_DIR}/files"
    FILES
        ${yacreader_file_files}
)
qt_add_resources(yacreader_gui "yacreader_files_es"
    PREFIX "/files"
    LANG "es_ES"
    BASE "${PROJECT_SOURCE_DIR}/files"
    FILES
        ${yacreader_file_files_es}
)
qt_add_resources(yacreader_gui "yacreader_changelog"
    PREFIX "/files"
    BASE "${PROJECT_SOURCE_DIR}"
    FILES
        ${PROJECT_SOURCE_DIR}/CHANGELOG.md
)
qt_add_resources(yacreader_gui "yacreader_themes"
    PREFIX "/themes"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/themes"
    FILES
        ${yacreader_theme_files}
)
qt_add_resources(yacreader_gui "yacreader_common_theme_images"
    PREFIX "/"
    BASE "${PROJECT_SOURCE_DIR}"
    FILES
        ${yacreader_common_theme_image_files}
)

# Translations
set(yacreader_translation_source_targets
    YACReader
    yacreader_gui
    yacreader_ocr
    yacreader_page_edit
    comic_backend
    common_gui
    custom_widgets_reader
    shortcuts_reader
)
qt_add_translations(YACReader
    SOURCE_TARGETS ${yacreader_translation_source_targets}
    LUPDATE_OPTIONS -no-obsolete
    TS_FILES
        yacreader_es.ts
        yacreader_fr.ts
        yacreader_ru.ts
        yacreader_pt.ts
        yacreader_pt_PT.ts
        yacreader_nl.ts
        yacreader_tr.ts
        yacreader_de.ts
        yacreader_zh_CN.ts
        yacreader_zh_TW.ts
        yacreader_zh_HK.ts
        yacreader_it.ts
        yacreader_ko.ts
        yacreader_en.ts
)
qt_add_lupdate(
    SOURCE_TARGETS ${yacreader_translation_source_targets}
    OPTIONS -no-obsolete
    TS_FILES yacreader_source.ts
    LUPDATE_TARGET YACReader_source_lupdate
)

# Everything the GUI objects need is PUBLIC: the app and the window tests both link this
# library, and an OBJECT library's PRIVATE link entries are not passed on to its consumers.
target_link_libraries(yacreader_gui PUBLIC
    Qt6::Concurrent
    Qt6::Core
    Qt6::Gui
    Qt6::GuiPrivate
    Qt6::Network
    Qt6::Widgets
    Qt6::Multimedia
    Qt6::TextToSpeech
    Qt6::Svg
    Qt6::Core5Compat
    comic_backend
    common_gui
    library_common
    rhi_flow_reader
    custom_widgets_reader
    shortcuts_reader
    cbx_backend
    image_processing
    QsLog
    yacreader_ocr
    yacreader_page_edit
)

target_link_libraries(YACReader PRIVATE yacreader_gui)

# Platform-specific
if(WIN32)
    target_sources(YACReader PRIVATE icon.rc)
    if(MSVC)
        target_sources(YACReader PRIVATE ${PROJECT_SOURCE_DIR}/cmake/windows/yacreader.manifest)
    endif()
    target_link_libraries(YACReader PRIVATE oleaut32 ole32 shell32 user32)
endif()

if(APPLE)
    target_sources(YACReader PRIVATE YACReader.icns)
    set_source_files_properties(YACReader.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    set_target_properties(YACReader PROPERTIES
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist"
        MACOSX_BUNDLE_GUI_IDENTIFIER "com.yacreader.YACReader"
        MACOSX_BUNDLE_BUNDLE_NAME "YACReader"
    )
    target_link_libraries(YACReader PRIVATE
        "-framework Foundation"
        "-framework ApplicationServices"
        "-framework AppKit"
    )
endif()

# Linux install
if(UNIX AND NOT APPLE)
    target_compile_definitions(YACReader PRIVATE
        "DATADIR=\"${CMAKE_INSTALL_FULL_DATADIR}\"")

    install(TARGETS YACReader RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(FILES
        "${PROJECT_SOURCE_DIR}/YACReader.1"
        DESTINATION ${CMAKE_INSTALL_MANDIR}/man1)
    install(FILES
        "${PROJECT_SOURCE_DIR}/YACReader.desktop"
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES
        "${PROJECT_SOURCE_DIR}/YACReader.svg"
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
endif()
