# Unified library browsing: the order of the comics of every library as one list

# ComicModel belongs to the app target, so its sources are compiled into the test the same
# way comic_model_test does it; the headers come from the db_helper include dirs.
qt_add_executable(unified_library_test
    main.cpp
    ${PROJECT_SOURCE_DIR}/YACReaderLibrary/db/comic_model.cpp
    ${PROJECT_SOURCE_DIR}/YACReaderLibrary/yacreader_comics_selection_helper.cpp
)
yacreader_apply_build_options(unified_library_test)
target_link_libraries(unified_library_test PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Sql
    Qt6::Test
    unified_library
    db_helper
    library_common
    common_all
    common_gui
)
add_test(NAME unified_library_test COMMAND unified_library_test)
set_tests_properties(unified_library_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
