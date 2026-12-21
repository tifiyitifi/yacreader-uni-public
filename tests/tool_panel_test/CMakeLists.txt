# tool panel: the one window a reader's tools live in. The sections, their fold,
# their order, the drop a drag leaves them at and the status line above them.

qt_add_executable(tool_panel_test
    main.cpp
)
yacreader_apply_build_options(tool_panel_test)

target_link_libraries(tool_panel_test PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Test
    yacreader_gui
)

add_test(NAME tool_panel_test COMMAND tool_panel_test)
set_tests_properties(tool_panel_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
