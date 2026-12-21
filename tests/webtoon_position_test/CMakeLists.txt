# webtoon reading position: the exact slice of a webtoon kept with its library
# record. The test checks the version rule and the SQLite store; no window or
# comic is opened.

qt_add_executable(webtoon_position_test
    main.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_position.h
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_store.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_store.h
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_state.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_state.h
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_user_layer.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_user_layer.h
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_slicer.h
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_background.h
)
yacreader_apply_build_options(webtoon_position_test)

target_include_directories(webtoon_position_test PRIVATE
    ${PROJECT_SOURCE_DIR}/YACReader
    ${PROJECT_SOURCE_DIR}/YACReaderLibrary
    ${PROJECT_SOURCE_DIR}/YACReaderLibrary/db
)

target_link_libraries(webtoon_position_test PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Sql
    Qt6::Test
    db_helper
    library_common
    common_gui
)

add_test(NAME webtoon_position_test COMMAND webtoon_position_test)
