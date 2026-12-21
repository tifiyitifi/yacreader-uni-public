# OCR worker client: start the real worker and exchange one request.
# Skipped when the runtime (worker + DLL + models) was not built alongside.
qt_add_executable(ocr_worker_client_test
    main.cpp
)
yacreader_apply_build_options(ocr_worker_client_test)

target_link_libraries(ocr_worker_client_test PRIVATE
    yacreader_ocr
    Qt6::Core
    Qt6::Gui
    Qt6::Network
    Qt6::Test
)

add_test(NAME ocr_worker_client_test COMMAND ocr_worker_client_test)
