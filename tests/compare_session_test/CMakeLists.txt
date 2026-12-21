# Page-number policy of the side-by-side comparison
#
# The class has no widget behind it, so it is compiled straight into the test, the same way
# the continuous view model test does.

qt_add_executable(compare_session_test
    main.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/compare/compare_session.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/compare/compare_session.h
)
yacreader_apply_build_options(compare_session_test)
target_include_directories(compare_session_test PRIVATE
    ${PROJECT_SOURCE_DIR}/YACReader/compare
)
target_link_libraries(compare_session_test PRIVATE
    Qt6::Core
    Qt6::Test
)
add_test(NAME compare_session_test COMMAND compare_session_test)
