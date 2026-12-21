# page-ops: the orientation of a page, kept with the library record of its comic
# or in a JSON file for a comic opened on its own.

qt_add_executable(page_transform_store_test
    main.cpp
)
yacreader_apply_build_options(page_transform_store_test)

target_include_directories(page_transform_store_test PRIVATE
    ${PROJECT_SOURCE_DIR}/YACReaderLibrary
    ${PROJECT_SOURCE_DIR}/YACReaderLibrary/db
)
target_link_libraries(page_transform_store_test PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Sql
    Qt6::Test
    yacreader_gui
    db_helper
    library_common
    common_gui
)

add_test(NAME page_transform_store_test COMMAND page_transform_store_test)
set_tests_properties(page_transform_store_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
