# Window-level tests for the OCR capture mode.
#
# Same setup as main_window_viewer_test: the test links the object library the reader is
# built from, so it drives the real MainWindowViewer, and it runs offscreen without a
# comic and without starting the application. It lives in a directory of its own so OCR
# changes add cases without editing the file the webtoon and comparison work grows.

qt_add_executable(ocr_window_test
    main.cpp
)
yacreader_apply_build_options(ocr_window_test)

target_link_libraries(ocr_window_test PRIVATE
    Qt6::Test
    yacreader_gui
)

add_test(NAME ocr_window_test COMMAND ocr_window_test)
set_tests_properties(ocr_window_test PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software"
    TIMEOUT 300
)
