# OCR model catalog and language resolution.
qt_add_executable(ocr_models_test
    main.cpp
)
yacreader_apply_build_options(ocr_models_test)

target_link_libraries(ocr_models_test PRIVATE
    yacreader_ocr
    Qt6::Core
    Qt6::Test
)

add_test(NAME ocr_models_test COMMAND ocr_models_test)
