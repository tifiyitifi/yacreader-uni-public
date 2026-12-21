# spread-join: page grouping and seam detection
#
# Pure functions over QImage, so the test compiles the module straight in and
# needs no window, no comic and no settings.

qt_add_executable(spread_detector_test
    main.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/spread_join/spread_detector.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/spread_join/spread_detector.h
    ${PROJECT_SOURCE_DIR}/YACReader/spread_join/spread_compose.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/spread_join/spread_compose.h
    ${PROJECT_SOURCE_DIR}/YACReader/spread_join/spread_scanner.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/spread_join/spread_scanner.h
)
yacreader_apply_build_options(spread_detector_test)

target_include_directories(spread_detector_test PRIVATE
    ${PROJECT_SOURCE_DIR}/YACReader
)

target_link_libraries(spread_detector_test PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Test
)

add_test(NAME spread_detector_test COMMAND spread_detector_test)
