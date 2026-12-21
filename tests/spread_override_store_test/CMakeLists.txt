# spread-join: the per-comic store of manual verdicts, in the library database
# or in the reader's cache for a comic opened on its own.
#
# The store only needs Qt and the database layer; no window, comic or detector.

qt_add_executable(spread_override_store_test
    main.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/spread_join/spread_override_store.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/spread_join/spread_override_store.h
    ${PROJECT_SOURCE_DIR}/YACReader/spread_join/spread_state.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/spread_join/spread_state.h
    ${PROJECT_SOURCE_DIR}/YACReader/spread_join/spread_storage.h
    ${PROJECT_SOURCE_DIR}/YACReader/spread_join/spread_detector.h
)
yacreader_apply_build_options(spread_override_store_test)

target_include_directories(spread_override_store_test PRIVATE
    ${PROJECT_SOURCE_DIR}/YACReader
    ${PROJECT_SOURCE_DIR}/YACReaderLibrary
    ${PROJECT_SOURCE_DIR}/YACReaderLibrary/db
)

target_link_libraries(spread_override_store_test PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Sql
    Qt6::Test
    db_helper
    library_common
    common_gui
)

add_test(NAME spread_override_store_test COMMAND spread_override_store_test)
