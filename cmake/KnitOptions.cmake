# Shared build settings for Knit's targets (libraries, backends, examples, tests).
# Included by the top-level CMakeLists.txt; the guard makes it run once per build.
# Expects KNIT_TOP_LEVEL to be set (ON when Knit is the main project, OFF when embedded).
include_guard(GLOBAL)

option(KNIT_WARNINGS "Strict warnings for Knit's own targets" ${KNIT_TOP_LEVEL})
set(KNIT_SANITIZE "" CACHE STRING "Sanitizers for every target, e.g. address,undefined (GCC/Clang) or address (MSVC)")

include(GNUInstallDirs)

# Sanitizers apply to everything in the build (dependencies too), as ASan requires.
if(KNIT_SANITIZE)
    if(MSVC)
        add_compile_options(/fsanitize=${KNIT_SANITIZE} /Zi)
        add_link_options(/INCREMENTAL:NO)
    else()
        add_compile_options(-fsanitize=${KNIT_SANITIZE} -fno-omit-frame-pointer -fno-sanitize-recover=all)
        add_link_options(-fsanitize=${KNIT_SANITIZE})
    endif()
    message(STATUS "Knit: sanitizers enabled (${KNIT_SANITIZE})")
endif()

function(knit_target_options target)
    target_compile_features(${target} PUBLIC cxx_std_20)
    set_target_properties(${target} PROPERTIES CXX_EXTENSIONS OFF)
    if(KNIT_WARNINGS)
        if(MSVC)
            target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
        else()
            target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wconversion
                -Wsign-conversion -Wold-style-cast -Wno-missing-field-initializers)
        endif()
    endif()
endfunction()

# doctest for the unit tests of every Knit library (fetched once).
macro(knit_fetch_doctest)
    if(NOT TARGET doctest::doctest)
        include(FetchContent)
        FetchContent_Declare(doctest
            GIT_REPOSITORY https://github.com/doctest/doctest.git
            GIT_TAG v2.4.12
            GIT_SHALLOW TRUE
            SYSTEM)
        set(DOCTEST_NO_INSTALL ON CACHE BOOL "" FORCE)
        FetchContent_MakeAvailable(doctest)
    endif()
endmacro()

# Registers a doctest executable as a CTest test, with the shared main (tests/main.cpp). When
# Knit::yoga is built, the same tests are registered again with Yoga as the layout engine
# (`<target>_yoga`, running `<target> --layout=yoga`).
function(knit_add_tests target)
    target_sources(${target} PRIVATE ${PROJECT_SOURCE_DIR}/tests/main.cpp)
    target_include_directories(${target} PRIVATE ${PROJECT_SOURCE_DIR}/tests)
    add_test(NAME ${target} COMMAND ${target})
    if(TARGET knit_yoga)
        target_link_libraries(${target} PRIVATE Knit::yoga)
        target_compile_definitions(${target} PRIVATE KNIT_TEST_HAVE_YOGA)
        add_test(NAME ${target}_yoga COMMAND ${target} --layout=yoga)
    endif()
endfunction()
