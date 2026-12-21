qt_add_executable(appearance_configuration_test
    main.cpp
)
yacreader_apply_build_options(appearance_configuration_test)
target_link_libraries(appearance_configuration_test PRIVATE
    Qt6::Core
    Qt6::Test
    common_gui
)
add_test(NAME appearance_configuration_test COMMAND appearance_configuration_test)
