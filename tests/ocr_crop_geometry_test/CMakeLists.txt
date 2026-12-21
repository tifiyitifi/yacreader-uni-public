# OCR crop geometry: handle hit-testing and drag math for the movable crop rectangle.
qt_add_executable(ocr_crop_geometry_test
    main.cpp
)
yacreader_apply_build_options(ocr_crop_geometry_test)

target_link_libraries(ocr_crop_geometry_test PRIVATE
    yacreader_ocr
    Qt6::Core
    Qt6::Test
)

add_test(NAME ocr_crop_geometry_test COMMAND ocr_crop_geometry_test)
