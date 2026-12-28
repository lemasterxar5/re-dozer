# The recompiled game: generated/c (from dozer-recomp) as one static archive.
file(GLOB dozer_game_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/../generated/c/dozer_*.c")
if(NOT dozer_game_sources)
    message(FATAL_ERROR "generated/c is empty: run dozer-recomp emit first (see README.md)")
endif()
add_library(dozer_game STATIC ${dozer_game_sources})
target_include_directories(dozer_game PUBLIC "${CMAKE_CURRENT_LIST_DIR}/../switch/include")
target_compile_options(dozer_game PRIVATE -w -fno-strict-aliasing)
