# Knit: a retained-mode C++20 UI library. A widget tree laid out with flexbox, styled with
# CSS-subset style sheets and built from code, .kui markup or (later) Python.
#   Knit::core      math, fonts, draw lists, input (the renderer contract: DrawData)
#   Knit::retained  widgets, layout, styles, markup, events, data binding
#   Knit::yoga      optional layout engine over Yoga (Yoga is found or fetched)
#   Knit::opengl    renderer backend, OpenGL 3.3 / ES 3.0 (no dependencies)
#   Knit::vulkan    renderer backend, Vulkan 1.3 (optional)
cmake_minimum_required(VERSION 3.24)

project(Knit
    VERSION 0.1.0
    DESCRIPTION "Retained-mode C++ UI library: flexbox layout, CSS styles, markup and data binding"
    LANGUAGES CXX)

# Top level when configured directly (not embedded with add_subdirectory / FetchContent).
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(KNIT_TOP_LEVEL ON)
else()
    set(KNIT_TOP_LEVEL OFF)
endif()

option(KNIT_BUILD_EXAMPLES "Build the demo app (SDL3 + OpenGL; SDL3 is found or fetched)" ${KNIT_TOP_LEVEL})
option(KNIT_BUILD_TESTS "Build unit tests" ${KNIT_TOP_LEVEL})
option(KNIT_INSTALL "Generate install rules and a CMake package" ${KNIT_TOP_LEVEL})
option(KNIT_BUILD_OPENGL_BACKEND "Build Knit::opengl (renderer backend, no dependencies)" ${KNIT_TOP_LEVEL})
option(KNIT_BUILD_VULKAN_BACKEND "Build Knit::vulkan (renderer backend, needs Vulkan)" OFF)
option(KNIT_VULKAN_USE_VOLK "Vulkan backend: use an existing volk target instead of the loader" OFF)
option(KNIT_BUILD_YOGA "Build Knit::yoga, a layout engine over Yoga (Yoga is found or fetched)" ${KNIT_TOP_LEVEL})
option(KNIT_BUILD_DOCS "Add a knit_docs target (API reference with Doxygen, if found)" ${KNIT_TOP_LEVEL})

if(KNIT_TOP_LEVEL)
    set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
    if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
        set(CMAKE_BUILD_TYPE Debug CACHE STRING "" FORCE)
    endif()
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
endif()

include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/KnitOptions.cmake)

set(KNIT_PUBLIC_INCLUDES
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

# ---- Knit::core ---------------------------------------------------------------------------
# Static by design: the API has no export macros yet.
add_library(knit_core STATIC
    src/core/DrawList.cpp
    src/core/Font.cpp
    src/core/Image.cpp)
add_library(Knit::core ALIAS knit_core)
set_target_properties(knit_core PROPERTIES EXPORT_NAME core OUTPUT_NAME knit_core POSITION_INDEPENDENT_CODE ON)
target_include_directories(knit_core PUBLIC ${KNIT_PUBLIC_INCLUDES})
# stb_truetype is vendored (public domain / MIT) and compiled privately into the library.
target_include_directories(knit_core SYSTEM PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/stb)
knit_target_options(knit_core)

# Bundled default fonts, for hosts that want them (Inter, SIL OFL 1.1).
set(KNIT_FONT_DIR ${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts CACHE INTERNAL "Knit bundled fonts")

# ---- Knit::retained -----------------------------------------------------------------------
add_library(knit_retained STATIC
    src/Binding.cpp
    src/Document.cpp
    src/FlexLayout.cpp
    src/Input.cpp
    src/Markup.cpp
    src/Paint.cpp
    src/Registry.cpp
    src/Style.cpp
    src/StyleProperties.cpp
    src/StyleSheet.cpp
    src/Theme.cpp
    src/Widget.cpp
    src/widgets/Button.cpp
    src/widgets/Image.cpp
    src/widgets/Label.cpp
    src/widgets/ScrollView.cpp
    src/widgets/Slider.cpp
    src/widgets/SplitView.cpp
    src/widgets/TextField.cpp
    src/widgets/TextWidget.cpp
    src/widgets/Toggle.cpp
    src/widgets/TreeView.cpp
    src/widgets/VirtualList.cpp)
add_library(Knit::retained ALIAS knit_retained)
set_target_properties(knit_retained PROPERTIES EXPORT_NAME retained OUTPUT_NAME knit_retained POSITION_INDEPENDENT_CODE ON)
target_include_directories(knit_retained
    PUBLIC ${KNIT_PUBLIC_INCLUDES}
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(knit_retained PUBLIC knit_core)
knit_target_options(knit_retained)

# ---- Knit::yoga (optional) -------------------------------------------------------------------
# The Yoga layout engine, chosen in code with Document::setLayoutEngine(makeYogaLayoutEngine()).
if(KNIT_BUILD_YOGA)
    include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/KnitYoga.cmake)
    knit_find_yoga()
    add_library(knit_yoga STATIC src/yoga/YogaLayout.cpp)
    add_library(Knit::yoga ALIAS knit_yoga)
    set_target_properties(knit_yoga PROPERTIES EXPORT_NAME yoga OUTPUT_NAME knit_yoga POSITION_INDEPENDENT_CODE ON)
    target_include_directories(knit_yoga PUBLIC ${KNIT_PUBLIC_INCLUDES})
    target_link_libraries(knit_yoga PUBLIC knit_retained PRIVATE ${KNIT_YOGA_TARGET})
    knit_target_options(knit_yoga)
endif()

# ---- Renderer backends (optional; they depend only on Knit::core) ---------------------------
if(KNIT_BUILD_OPENGL_BACKEND OR KNIT_BUILD_EXAMPLES)
    add_subdirectory(backends/opengl)   # the examples draw with it
endif()
if(KNIT_BUILD_VULKAN_BACKEND)
    add_subdirectory(backends/vulkan)
endif()

# ---- Examples & tests ---------------------------------------------------------------------
if(KNIT_BUILD_TESTS)
    enable_testing() # before the examples, which add tests of their own
    add_subdirectory(tests)
endif()

if(KNIT_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()

# ---- Install / package --------------------------------------------------------------------
if(KNIT_INSTALL)
    include(CMakePackageConfigHelpers)
    if(KNIT_BUILD_VULKAN_BACKEND AND NOT KNIT_VULKAN_USE_VOLK)
        set(KNIT_EXPORT_VULKAN ON)
    else()
        set(KNIT_EXPORT_VULKAN OFF)
    endif()
    set(KNIT_INSTALL_TARGETS knit_core knit_retained)
    set(KNIT_EXPORT_YOGA OFF)
    if(KNIT_BUILD_YOGA)
        if(KNIT_YOGA_IMPORTED)
            list(APPEND KNIT_INSTALL_TARGETS knit_yoga)
            set(KNIT_EXPORT_YOGA ON)
        else()
            message(STATUS "Knit: Knit::yoga is not installed (it uses a fetched Yoga; install Yoga to package it)")
        endif()
    endif()
    install(TARGETS ${KNIT_INSTALL_TARGETS} EXPORT KnitTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
    install(DIRECTORY include/knit DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
    install(DIRECTORY assets/fonts DESTINATION ${CMAKE_INSTALL_DATADIR}/Knit)
    install(EXPORT KnitTargets NAMESPACE Knit:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Knit)
    configure_package_config_file(cmake/KnitConfig.cmake.in
        ${CMAKE_CURRENT_BINARY_DIR}/KnitConfig.cmake
        INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Knit
        PATH_VARS CMAKE_INSTALL_DATADIR)
    write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/KnitConfigVersion.cmake
        COMPATIBILITY SameMinorVersion)
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/KnitConfig.cmake ${CMAKE_CURRENT_BINARY_DIR}/KnitConfigVersion.cmake
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Knit)
endif()

# ---- API reference ----------------------------------------------------------------------------
# `cmake --build build --target knit_docs` writes build/docs/html/index.html.
if(KNIT_BUILD_DOCS)
    find_package(Doxygen QUIET)
    if(DOXYGEN_FOUND)
        set(DOXYGEN_PROJECT_NAME "Knit")
        set(DOXYGEN_PROJECT_BRIEF "${PROJECT_DESCRIPTION}")
        set(DOXYGEN_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/docs)
        set(DOXYGEN_USE_MDFILE_AS_MAINPAGE ${CMAKE_CURRENT_SOURCE_DIR}/README.md)
        set(DOXYGEN_EXTRACT_ALL YES)
        set(DOXYGEN_EXCLUDE_SYMBOLS "detail" "*::Impl")
        set(DOXYGEN_JAVADOC_AUTOBRIEF YES)
        set(DOXYGEN_GENERATE_TREEVIEW YES)
        set(DOXYGEN_WARN_IF_UNDOCUMENTED NO)
        set(DOXYGEN_QUIET YES)
        doxygen_add_docs(knit_docs
            ${CMAKE_CURRENT_SOURCE_DIR}/include
            ${CMAKE_CURRENT_SOURCE_DIR}/backends/opengl/include
            ${CMAKE_CURRENT_SOURCE_DIR}/backends/vulkan/include
            ${CMAKE_CURRENT_SOURCE_DIR}/README.md
            COMMENT "Knit API reference (build/docs/html)")
    endif()
endif()
