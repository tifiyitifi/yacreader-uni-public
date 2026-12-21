# Unified library browsing (fork-only): the comics of every configured library as one
# ordered list. Kept additive so it can be dropped as a whole if upstream ships the same
# capability; see the upstream-tracking rules in AGENTS.md.

add_library(unified_library STATIC
    unified_library_order.h
    unified_library_order.cpp
    unified_library_pager.h
    unified_library_pager.cpp
    unified_library_random.h
    unified_library_random.cpp
    unified_library_sources.h
    unified_library_sources.cpp
    unified_library_session.h
    unified_library_session.cpp
    unified_comic_model.h
    unified_comic_model.cpp
    unified_library_search.h
    unified_library_search.cpp
    unified_panel_plan.h
    unified_panel_plan.cpp
    unified_directory_model.h
    unified_directory_model.cpp
)
target_include_directories(unified_library PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)
yacreader_apply_build_options(unified_library)
target_link_libraries(unified_library PUBLIC
    Qt6::Core
    Qt6::Concurrent
    Qt6::Sql
    common_all
    db_helper
    QsLog
)
