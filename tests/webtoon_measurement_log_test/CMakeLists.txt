# webtoon measurement log: the page measurement and the seam answers appended
# one record at a time, so they outlive the cache's book limit and a session
# that stops halfway keeps what it measured.
#
# Pure serialization over a temporary directory: no window, no archive.

qt_add_executable(webtoon_measurement_log_test
    main.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_measurement_log.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_measurement_log.h
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_detector.h
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_cache.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_cache.h
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_state.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_state.h
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_user_layer.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_user_layer.h
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_slicer.h
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_background.h
)
yacreader_apply_build_options(webtoon_measurement_log_test)

target_include_directories(webtoon_measurement_log_test PRIVATE
    ${PROJECT_SOURCE_DIR}/YACReader
)

target_link_libraries(webtoon_measurement_log_test PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Test
    yr_global
)

add_test(NAME webtoon_measurement_log_test COMMAND webtoon_measurement_log_test)
