qt_add_executable(missing_comic_test
    main.cpp
)
yacreader_apply_build_options(missing_comic_test)
target_include_directories(missing_comic_test PRIVATE
    ${CMAKE_SOURCE_DIR}/YACReaderLibrary
)
target_link_libraries(missing_comic_test PRIVATE
    Qt6::Core
    Qt6::Test
    library_common
)

add_test(NAME missing_comic_test COMMAND missing_comic_test)
