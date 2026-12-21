# The dialogue of a turned webtoon slice, without the real OCR engine: a fake
# recognizer answers the requests, so the suite can assert what image the
# provider composed, when it caches it and which late answer it drops.

qt_add_executable(ocr_note_test
    main.cpp
)
yacreader_apply_build_options(ocr_note_test)

target_link_libraries(ocr_note_test PRIVATE
    Qt6::Test
    yacreader_gui
)

add_test(NAME ocr_note_test COMMAND ocr_note_test)
set_tests_properties(ocr_note_test PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)
