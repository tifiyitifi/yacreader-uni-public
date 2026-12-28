# Shared reader preferences: the reader's settings path and basic display rules.
qt_add_executable(reader_preferences_test
    main.cpp
)
yacreader_apply_build_options(reader_preferences_test)

target_link_libraries(reader_preferences_test PRIVATE
    yr_global
    Qt6::Core
    Qt6::Test
)

add_test(NAME reader_preferences_test COMMAND reader_preferences_test)
