# Random comic: reading state, weights, the uniform mode and the shared preferences.

qt_add_executable(random_comic_test
    main.cpp
)
yacreader_apply_build_options(random_comic_test)
target_link_libraries(random_comic_test PRIVATE
    Qt6::Core
    Qt6::Test
    common_all
)
add_test(NAME random_comic_test COMMAND random_comic_test)
