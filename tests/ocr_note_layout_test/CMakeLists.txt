# The dialogue note of a turned webtoon slice: where it goes, and what happens
# when the gap above the page is too short. Pure geometry, no window.

qt_add_executable(ocr_note_layout_test
    main.cpp
)
yacreader_apply_build_options(ocr_note_layout_test)

target_link_libraries(ocr_note_layout_test PRIVATE
    Qt6::Test
    yacreader_gui
)

add_test(NAME ocr_note_layout_test COMMAND ocr_note_layout_test)
set_tests_properties(ocr_note_layout_test PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)
