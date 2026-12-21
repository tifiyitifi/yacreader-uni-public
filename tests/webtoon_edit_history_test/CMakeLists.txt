# webtoon edit history: the in-memory undo stack of one book. Pure data, so the
# test needs no window, no comic and no settings.

qt_add_executable(webtoon_edit_history_test
    main.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_edit_history.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_edit_history.h
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_user_layer.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_user_layer.h
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_state.h
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_transform.h
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_slicer.h
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_background.h
)
yacreader_apply_build_options(webtoon_edit_history_test)

target_include_directories(webtoon_edit_history_test PRIVATE
    ${PROJECT_SOURCE_DIR}/YACReader
)

target_link_libraries(webtoon_edit_history_test PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Test
)

add_test(NAME webtoon_edit_history_test COMMAND webtoon_edit_history_test)
