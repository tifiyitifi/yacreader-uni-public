# webtoon gate: the counters a rule change is judged by
#
# The gate lives in the repository (YACReader/webtoon/webtoon_gate.h) so this
# test and the local probe run the same code. The corpus is generated here: the
# real sample books stay local (see docs/features/webtoon-slicing/testing.md).

qt_add_executable(webtoon_corpus_test
    main.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_gate.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_gate.h
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_slicer.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_slicer.h
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_background.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/webtoon/webtoon_background.h
)
yacreader_apply_build_options(webtoon_corpus_test)

target_include_directories(webtoon_corpus_test PRIVATE
    ${PROJECT_SOURCE_DIR}/YACReader
)

target_link_libraries(webtoon_corpus_test PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Test
)

add_test(NAME webtoon_corpus_test COMMAND webtoon_corpus_test)
