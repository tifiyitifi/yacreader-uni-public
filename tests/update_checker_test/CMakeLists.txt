# Shared update check: release tag decisions, settings and the network checker.
qt_add_executable(update_checker_test
    main.cpp
)
yacreader_apply_build_options(update_checker_test)

target_link_libraries(update_checker_test PRIVATE
    common_gui
    Qt6::Core
    Qt6::Network
    Qt6::Test
)

add_test(NAME update_checker_test COMMAND update_checker_test)
