# webtoon sidecar: the cut data stored next to a comic
#
# Pure serialization over a temporary directory: no window, no archive and no
# library. The content blob is the one the database and the cache use, so the
# test compiles its encoder in as well.

qt_add_executable(webtoon_sidecar_test
    main.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_sidecar.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_sidecar.h
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_state.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_state.h
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_user_layer.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_user_layer.h
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_slicer.h
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_background.h
)
yacreader_apply_build_options(webtoon_sidecar_test)

target_include_directories(webtoon_sidecar_test PRIVATE
    ${PROJECT_SOURCE_DIR}/YACReader
)

target_link_libraries(webtoon_sidecar_test PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Test
    yr_global
)

add_test(NAME webtoon_sidecar_test COMMAND webtoon_sidecar_test)
