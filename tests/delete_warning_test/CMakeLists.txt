# The confirmation of a deletion: what it asks, and the keys that answer it.
#
# Both dialogs answer Delete with Yes; a held key does not count, and the
# arrow keys move the focus between the two answers. The suite runs offscreen
# and answers the modal box from a timer, like a reader would.

qt_add_executable(delete_warning_test
    main.cpp
)
yacreader_apply_build_options(delete_warning_test)

target_link_libraries(delete_warning_test PRIVATE
    Qt6::Test
    common_gui
)

add_test(NAME delete_warning_test COMMAND delete_warning_test)
set_tests_properties(delete_warning_test PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)
