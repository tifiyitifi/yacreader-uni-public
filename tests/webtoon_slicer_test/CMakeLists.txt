# webtoon slicing: the detection rule and the slice table
#
# Pure functions over page shapes and QImage bands, so the test needs no window
# and no comic. The cache and the scanner are exercised by the reader tests.

qt_add_executable(webtoon_slicer_test
    main.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_detector.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_detector.h
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_slicer.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_slicer.h
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_state.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_state.h
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_background.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_background.h
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_scanner.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_scanner.h
)
yacreader_apply_build_options(webtoon_slicer_test)

target_include_directories(webtoon_slicer_test PRIVATE
    ${PROJECT_SOURCE_DIR}/YACReader
)

target_link_libraries(webtoon_slicer_test PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Test
)

add_test(NAME webtoon_slicer_test COMMAND webtoon_slicer_test)
