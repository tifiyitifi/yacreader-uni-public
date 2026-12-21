# webtoon source map: the strip of source pages beside the page in the
# processing mode. A widget test: the pages are laid out in the strip and a grab
# checks what a dropped range paints.

qt_add_executable(webtoon_source_map_test
    main.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_source_map.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_source_map.h
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_region_model.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_region_model.h
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_user_layer.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_user_layer.h
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_slicer.h
    ${PROJECT_SOURCE_DIR}/YACReader/page_edit/page_edit_overlay.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/page_edit/page_edit_overlay.h
)
yacreader_apply_build_options(webtoon_source_map_test)

target_include_directories(webtoon_source_map_test PRIVATE
    ${PROJECT_SOURCE_DIR}/YACReader
    ${PROJECT_SOURCE_DIR}/YACReader/page_edit
)

target_link_libraries(webtoon_source_map_test PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Test
)

add_test(NAME webtoon_source_map_test COMMAND webtoon_source_map_test)
set_tests_properties(webtoon_source_map_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
