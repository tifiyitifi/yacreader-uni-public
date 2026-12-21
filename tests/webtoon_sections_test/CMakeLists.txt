# webtoon sections: the tools of the processing mode as the sections of one
# tool window. A widget test: the sections, the fold between the browsing and the
# drawing controls, the history, the gear and the help, without a comic.

qt_add_executable(webtoon_sections_test
    main.cpp
)
yacreader_apply_build_options(webtoon_sections_test)

target_link_libraries(webtoon_sections_test PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Test
    yacreader_gui
)

add_test(NAME webtoon_sections_test COMMAND webtoon_sections_test)
set_tests_properties(webtoon_sections_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
