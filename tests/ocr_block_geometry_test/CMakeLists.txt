# OCR block geometry: where a recognized line sits on the page, and when a
# smaller selection can keep the previous answer.
qt_add_executable(ocr_block_geometry_test
    main.cpp
)
yacreader_apply_build_options(ocr_block_geometry_test)

target_link_libraries(ocr_block_geometry_test PRIVATE
    yacreader_ocr
    Qt6::Core
    Qt6::Gui
    Qt6::Test
)

add_test(NAME ocr_block_geometry_test COMMAND ocr_block_geometry_test)
