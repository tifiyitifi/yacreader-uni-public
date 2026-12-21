# Window-level tests for the reader window.
#
# The test links the object library the reader is built from, so it drives the real
# MainWindowViewer: same actions, same shortcuts, same theme. It runs offscreen, without
# a comic and without starting the application, so it never touches a library database or
# the recent files list.

qt_add_executable(main_window_viewer_test
    main.cpp
)
yacreader_apply_build_options(main_window_viewer_test)

target_link_libraries(main_window_viewer_test PRIVATE
    Qt6::Test
    yacreader_gui
)

add_test(NAME main_window_viewer_test COMMAND main_window_viewer_test)
set_tests_properties(main_window_viewer_test PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software"
    # The suite builds a window per case and takes over five minutes here (a
    # debug build is closer to twenty-two); ctest also runs the other suites
    # beside it, so the cap has to leave room for both without turning a slow
    # machine into a failure.
    TIMEOUT 1800
)
