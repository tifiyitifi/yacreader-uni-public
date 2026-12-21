# OCR result ordering and tiling: pure functions, no window and no model.
qt_add_executable(ocr_result_layout_test
    main.cpp
)
yacreader_apply_build_options(ocr_result_layout_test)

target_link_libraries(ocr_result_layout_test PRIVATE
    yacreader_ocr
    Qt6::Core
    Qt6::Test
)

add_test(NAME ocr_result_layout_test COMMAND ocr_result_layout_test)
