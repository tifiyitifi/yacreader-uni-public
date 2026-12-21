# Fork-only small features of the library window (search history, and whatever comes next).
# One static library for the whole layer, one subdirectory per feature, so the window's own
# folder does not grow with every small addition. Widgets are required: this library is only
# built for the GUI application, inside the BUILD_SERVER_STANDALONE guard of the parent
# CMakeLists.txt.
#
# The dependency direction is one way: yacreaderlibrary_gui -> library_features. Nothing in
# here may include a dialog or the window itself; a feature that needs one emits a signal and
# the window connects it.

add_library(library_features STATIC
    search_filter_items.h
    search_filter_items.cpp
    search_history/search_history_store.h
    search_history/search_history_store.cpp
    search_history/search_history_popup.h
    search_history/search_history_popup.cpp
)

target_include_directories(library_features PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/search_history
)

yacreader_apply_build_options(library_features)

target_link_libraries(library_features PUBLIC
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    common_all
)
