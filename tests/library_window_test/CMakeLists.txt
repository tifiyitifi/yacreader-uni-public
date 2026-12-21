# Window-level tests for the library window.
#
# The test links the object library the application is built from, so it drives the real
# LibraryWindow: same classes, same resources, same theme. It runs offscreen, without a
# desktop and without starting the application.

qt_add_executable(library_window_test
    main.cpp
)
yacreader_apply_build_options(library_window_test)

target_link_libraries(library_window_test PRIVATE
    Qt6::Test
    yacreaderlibrary_gui
)

add_test(NAME library_window_test COMMAND library_window_test)
set_tests_properties(library_window_test PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software"
    # Measured 122 s on its own and past 240 s when it runs behind other suites in
    # the same ctest call, so the old cap turned a complete pass into a timeout on a
    # busy machine. It gets the same room as the reader's window suite instead of a
    # tight cap.
    TIMEOUT 900
)
