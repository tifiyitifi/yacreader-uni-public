# webtoon cut overlay: the marks of the line editor over one page. A widget
# test: the pointer is driven the way a reader drives it, and a grab checks
# what a dropped region paints.
#
# The badge it draws comes from the page-edit overlay, so that file is compiled
# in instead of the library that also carries the archive writer.

qt_add_executable(webtoon_cut_overlay_test
    main.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_cut_overlay.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_cut_overlay.h
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_region_model.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_region_model.h
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_user_layer.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_user_layer.h
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_slicer.h
    ${PROJECT_SOURCE_DIR}/YACReader/page_edit/page_edit_overlay.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/page_edit/page_edit_overlay.h
)
yacreader_apply_build_options(webtoon_cut_overlay_test)

target_include_directories(webtoon_cut_overlay_test PRIVATE
    ${PROJECT_SOURCE_DIR}/YACReader
    ${PROJECT_SOURCE_DIR}/YACReader/page_edit
)

target_link_libraries(webtoon_cut_overlay_test PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Test
)

add_test(NAME webtoon_cut_overlay_test COMMAND webtoon_cut_overlay_test)
set_tests_properties(webtoon_cut_overlay_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
