# Search history of the library search field: recording, dedupe, cap, deletion and the token
# matching the popup filters with.
qt_add_executable(search_history_test
    main.cpp
)
yacreader_apply_build_options(search_history_test)

target_link_libraries(search_history_test PRIVATE
    library_features
    Qt6::Core
    Qt6::Test
)

add_test(NAME search_history_test COMMAND search_history_test)
