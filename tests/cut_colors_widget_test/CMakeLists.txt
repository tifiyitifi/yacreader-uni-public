# The two rows that edit the cut-mark colours, against the shared appearance
# settings. A widget test: the fields are driven the way a reader drives them.
qt_add_executable(cut_colors_widget_test
    main.cpp
)
yacreader_apply_build_options(cut_colors_widget_test)
target_link_libraries(cut_colors_widget_test PRIVATE
    common_gui
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Test
)
add_test(NAME cut_colors_widget_test COMMAND cut_colors_widget_test)
set_tests_properties(cut_colors_widget_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
