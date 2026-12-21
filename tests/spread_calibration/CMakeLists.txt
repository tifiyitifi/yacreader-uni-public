# spread-join: local calibration for the seam thresholds.
#
# Prints, for every adjacent pair of a folder of pages, what the detector
# says at each sensitivity level. Without arguments it prints this help and
# exits 0, so it is a tool and not a test.

qt_add_executable(spread_calibration
    main.cpp
    ${PROJECT_SOURCE_DIR}/common/qnaturalsorting.cpp
    ${PROJECT_SOURCE_DIR}/common/qnaturalsorting.h
    ${PROJECT_SOURCE_DIR}/YACReader/spread_join/spread_detector.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/spread_join/spread_detector.h
    ${PROJECT_SOURCE_DIR}/YACReader/spread_join/spread_compose.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/spread_join/spread_compose.h
)
yacreader_apply_build_options(spread_calibration)

target_include_directories(spread_calibration PRIVATE
    ${PROJECT_SOURCE_DIR}/common
    ${PROJECT_SOURCE_DIR}/YACReader
)

target_link_libraries(spread_calibration PRIVATE
    Qt6::Core
    Qt6::Gui
)
