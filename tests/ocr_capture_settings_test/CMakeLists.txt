# Shared OCR capture settings and the folder resolution both apps use.
qt_add_executable(ocr_capture_settings_test
    main.cpp
)
yacreader_apply_build_options(ocr_capture_settings_test)

target_link_libraries(ocr_capture_settings_test PRIVATE
    yr_global
    Qt6::Core
    Qt6::Test
)

add_test(NAME ocr_capture_settings_test COMMAND ocr_capture_settings_test)
