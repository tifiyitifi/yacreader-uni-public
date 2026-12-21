# OCR filename template: placeholders, optional segments and Windows-safe names.
qt_add_executable(ocr_filename_template_test
    main.cpp
)
yacreader_apply_build_options(ocr_filename_template_test)

target_link_libraries(ocr_filename_template_test PRIVATE
    yacreader_ocr
    Qt6::Core
    Qt6::Test
)

add_test(NAME ocr_filename_template_test COMMAND ocr_filename_template_test)
