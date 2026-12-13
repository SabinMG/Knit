# knit_files: a file browser example (folder tree, grid/list, details, context menu, dialogs).
# Markup (.kui) + CSS, behaviour in C++, drawn with Knit::opengl.
add_executable(knit_files main.cpp Files.cpp Sdl3Platform.cpp)
target_link_libraries(knit_files PRIVATE Knit::retained Knit::opengl SDL3::SDL3)
knit_target_options(knit_files)
# The .kui / .css files from the source tree, so editing the sheet hot-reloads the running app.
target_compile_definitions(knit_files PRIVATE KNIT_FILES_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
# Fonts load from <exe dir>/fonts.
add_custom_command(TARGET knit_files POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:knit_files>/fonts
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${KNIT_FONT_DIR}/Inter-Regular.ttf ${KNIT_FONT_DIR}/Inter-SemiBold.ttf
        ${KNIT_FONT_DIR}/Inter-LICENSE.txt $<TARGET_FILE_DIR:knit_files>/fonts
    VERBATIM)

# Headless tests: the real markup and behaviour driven with simulated input (no SDL).
if(KNIT_BUILD_TESTS)
    knit_fetch_doctest()
    add_executable(knit_files_tests tests/FilesTests.cpp Files.cpp)
    target_link_libraries(knit_files_tests PRIVATE Knit::retained doctest::doctest)
    target_include_directories(knit_files_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/tests)
    target_compile_definitions(knit_files_tests PRIVATE KNIT_FILES_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    knit_target_options(knit_files_tests)
    knit_add_tests(knit_files_tests) # also knit_files_tests_yoga, with the Yoga layout engine
endif()
