# webtoon region model: the bands of a page between its cut lines, the region a
# pointer is on, and what switching a region does to the reader's dropped
# ranges. Pure data, so the test needs no window and no comic.
#
# The user layer is compiled in as well: a region is built from the lines and
# ranges it holds.

qt_add_executable(webtoon_region_model_test
    main.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_region_model.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_region_model.h
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_user_layer.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_user_layer.h
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_slicer.h
)
yacreader_apply_build_options(webtoon_region_model_test)

target_include_directories(webtoon_region_model_test PRIVATE
    ${PROJECT_SOURCE_DIR}/YACReader
)

target_link_libraries(webtoon_region_model_test PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Test
)

add_test(NAME webtoon_region_model_test COMMAND webtoon_region_model_test)
