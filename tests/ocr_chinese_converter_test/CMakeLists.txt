# OpenCC dictionary conversion: phrase matching, direction and kana guard.
qt_add_executable(ocr_chinese_converter_test
    main.cpp
)
yacreader_apply_build_options(ocr_chinese_converter_test)

target_link_libraries(ocr_chinese_converter_test PRIVATE
    yacreader_ocr
    Qt6::Core
    Qt6::Test
)

add_test(NAME ocr_chinese_converter_test COMMAND ocr_chinese_converter_test)
