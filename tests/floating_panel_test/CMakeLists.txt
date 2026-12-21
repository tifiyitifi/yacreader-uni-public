# floating panel: the drag, the clamp, the stored place and the corner handle
# every floating panel shares. A widget test, without a comic or a reader.

qt_add_executable(floating_panel_test
    main.cpp
)
yacreader_apply_build_options(floating_panel_test)

target_link_libraries(floating_panel_test PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Test
    yacreader_gui
)

add_test(NAME floating_panel_test COMMAND floating_panel_test)
set_tests_properties(floating_panel_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
