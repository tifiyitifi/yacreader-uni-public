# Removing pages from a copy: the page order of the archive, the name of the
# copy and the file that comes out of the writer.
qt_add_executable(page_edit_test
    main.cpp
)
yacreader_apply_build_options(page_edit_test)

target_link_libraries(page_edit_test PRIVATE
    yacreader_page_edit
    db_helper
    library_common
    Qt6::Core
    Qt6::Test
)

add_test(NAME page_edit_test COMMAND page_edit_test)
