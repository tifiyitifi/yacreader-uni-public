# Version label test

qt_add_executable(version_label_test
    main.cpp
)
yacreader_apply_build_options(version_label_test)
target_link_libraries(version_label_test PRIVATE
    yr_global
    Qt6::Core
    Qt6::Test
)
add_test(NAME version_label_test COMMAND version_label_test)
