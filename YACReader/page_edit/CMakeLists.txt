# The cut plan of a comic: in/out ranges, pages marked for removal, the rules
# that turn them into a page selection, the stored plan, and the writer that
# produces the new archive.
#
# The model is pure code over a path and page counts, so the unit tests exercise
# it without a window; the reader only supplies the marks and the target name.

set(yacreader_page_edit_sources
    page_edit_marks.h
    page_edit_marks.cpp
    page_edit_segments.h
    page_edit_segments.cpp
    page_edit_plan.h
    page_edit_plan.cpp
    page_edit_plan_history.h
    page_edit_plan_history.cpp
    page_edit_overlay.h
    page_edit_overlay.cpp
    page_edit_plan_store.h
    page_edit_plan_store.cpp
    page_edit_naming.h
    page_edit_naming.cpp
    pair_alignment.h
    pair_alignment.cpp
    pair_verifier.h
    pair_verifier.cpp
    page_edit_writer.h
    page_edit_writer.cpp
    page_edit_slice.h
)

add_library(yacreader_page_edit STATIC ${yacreader_page_edit_sources})
yacreader_apply_build_options(yacreader_page_edit)

target_include_directories(yacreader_page_edit PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(yacreader_page_edit PUBLIC
    Qt6::Core
    Qt6::Gui
    filename_template
    comic_backend
    cbx_backend
    common_all
)
