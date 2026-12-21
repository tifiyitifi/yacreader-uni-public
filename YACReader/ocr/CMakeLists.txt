# OCR capture: shared worker plumbing plus the pure layout/tiling code.
#
# The reader links yacreader_ocr for the client side in the UI phases; Phase 1
# only needs the worker executable, but keeping the common code in a library
# lets the unit tests exercise it without a window.

set(yacreader_ocr_sources
    ocr_types.h
    ocr_crop_geometry.h
    ocr_crop_geometry.cpp
    ocr_block_geometry.h
    ocr_block_geometry.cpp
    ocr_result_layout.h
    ocr_result_layout.cpp
    ocr_tiling.h
    ocr_tiling.cpp
    ocr_paths.h
    ocr_paths.cpp
    ocr_pipeline.h
    ocr_pipeline.cpp
    ocr_filename_template.h
    ocr_filename_template.cpp
    ocr_chinese_converter.h
    ocr_chinese_converter.cpp
    ocr_models.h
    ocr_models.cpp
    ocr_recognizer.h
    ocr_service.h
    ocr_service.cpp
    ocr_worker_client.h
    ocr_worker_client.cpp
    rapidocr/rapidocr_api.h
    rapidocr/rapidocr_loader.h
    rapidocr/rapidocr_loader.cpp
)

add_library(yacreader_ocr STATIC ${yacreader_ocr_sources})
yacreader_apply_build_options(yacreader_ocr)

target_include_directories(yacreader_ocr PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(yacreader_ocr PUBLIC
    Qt6::Core
    Qt6::Gui
    Qt6::Network
    filename_template
)

# --- yacreader-ocr worker ---
qt_add_executable(yacreader-ocr
    worker/main.cpp
    worker/ocr_worker_server.h
    worker/ocr_worker_server.cpp
)
yacreader_apply_build_options(yacreader-ocr)

target_link_libraries(yacreader-ocr PRIVATE
    yacreader_ocr
    Qt6::Network
)

# Copy the bundled OCR runtime next to the worker. Everything lives in one
# `ocr` directory: the loader passes LOAD_WITH_ALTERED_SEARCH_PATH, so
# RapidOCR.dll finds onnxruntime.dll in its own directory even though the worker
# executable is one level up.
set(yacreader_ocr_runtime_dir "${PROJECT_SOURCE_DIR}/dependencies/ocr")
if(EXISTS "${yacreader_ocr_runtime_dir}")
    if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.26)
        add_custom_command(TARGET yacreader-ocr POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_directory_if_different
                "${yacreader_ocr_runtime_dir}"
                "$<TARGET_FILE_DIR:yacreader-ocr>/ocr"
            VERBATIM)
    else()
        add_custom_command(TARGET yacreader-ocr POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_directory
                "${yacreader_ocr_runtime_dir}"
                "$<TARGET_FILE_DIR:yacreader-ocr>/ocr"
            VERBATIM)
    endif()
else()
    message(STATUS "dependencies/ocr is missing: yacreader-ocr is built without models")
endif()
