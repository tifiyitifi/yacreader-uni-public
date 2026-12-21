qt_add_executable(comic_file_deletion_test
    main.cpp
)
yacreader_apply_build_options(comic_file_deletion_test)
target_link_libraries(comic_file_deletion_test PRIVATE
    Qt6::Core
    Qt6::Sql
    Qt6::Test
    db_helper
    library_common
)

add_test(NAME comic_file_deletion_test COMMAND comic_file_deletion_test)
