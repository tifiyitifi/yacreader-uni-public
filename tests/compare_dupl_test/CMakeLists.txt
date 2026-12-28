# compare-dupl: the AntiDupl comparison port
#
# Pure functions over QImage and features, so the test compiles the module in and needs
# no window, no comic and no settings file.

qt_add_executable(compare_dupl_test
    main.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/compare/dupl/dupl_analyzer.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/compare/dupl/dupl_analyzer.h
    ${PROJECT_SOURCE_DIR}/YACReader/compare/dupl/dupl_comparer.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/compare/dupl/dupl_comparer.h
    ${PROJECT_SOURCE_DIR}/YACReader/compare/dupl/dupl_feature.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/compare/dupl/dupl_feature.h
    ${PROJECT_SOURCE_DIR}/YACReader/compare/dupl/dupl_difference.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/compare/dupl/dupl_difference.h
    ${PROJECT_SOURCE_DIR}/YACReader/compare/dupl/dupl_matcher.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/compare/dupl/dupl_matcher.h
    ${PROJECT_SOURCE_DIR}/YACReader/compare/dupl/dupl_merge.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/compare/dupl/dupl_merge.h
    ${PROJECT_SOURCE_DIR}/YACReader/compare/dupl/dupl_export.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/compare/dupl/dupl_export.h
    ${PROJECT_SOURCE_DIR}/YACReader/compare/dupl/dupl_export_settings.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/compare/dupl/dupl_export_settings.h
    ${PROJECT_SOURCE_DIR}/YACReader/compare/dupl/dupl_export_plan.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/compare/dupl/dupl_export_plan.h
    ${PROJECT_SOURCE_DIR}/YACReader/compare/dupl/dupl_results_model.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/compare/dupl/dupl_results_model.h
    ${PROJECT_SOURCE_DIR}/YACReader/compare/dupl/dupl_settings.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/compare/dupl/dupl_settings.h
    ${PROJECT_SOURCE_DIR}/YACReader/compare/dupl/dupl_session.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/compare/dupl/dupl_session.h
    ${PROJECT_SOURCE_DIR}/YACReader/compare/dupl/dupl_session_store.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/compare/dupl/dupl_session_store.h
    ${PROJECT_SOURCE_DIR}/YACReader/compare/dupl/dupl_snapshot_page_source.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/compare/dupl/dupl_snapshot_page_source.h
    ${PROJECT_SOURCE_DIR}/common/zip_writer.cpp
    ${PROJECT_SOURCE_DIR}/common/zip_writer.h
)
yacreader_apply_build_options(compare_dupl_test)

target_include_directories(compare_dupl_test PRIVATE
    ${PROJECT_SOURCE_DIR}/YACReader
    ${PROJECT_SOURCE_DIR}/common
)

target_link_libraries(compare_dupl_test PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Test
)

add_test(NAME compare_dupl_test COMMAND compare_dupl_test)
set_tests_properties(compare_dupl_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
