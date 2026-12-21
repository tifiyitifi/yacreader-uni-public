# webtoon user layer: the reader's own lines and dropped ranges, applied after
# the automatic table. Pure data over bands, so the test needs no window and no
# comic.

qt_add_executable(webtoon_user_layer_test
    main.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_user_layer.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_user_layer.h
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_slicer.h
)
yacreader_apply_build_options(webtoon_user_layer_test)

target_include_directories(webtoon_user_layer_test PRIVATE
    ${PROJECT_SOURCE_DIR}/YACReader
)

target_link_libraries(webtoon_user_layer_test PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Test
)

add_test(NAME webtoon_user_layer_test COMMAND webtoon_user_layer_test)
