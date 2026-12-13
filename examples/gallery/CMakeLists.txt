# knit_gallery: every widget and feature, one page each. Markup (.kui) + CSS, behaviour in C++, drawn with Knit::opengl.
add_executable(knit_gallery main.cpp Gallery.cpp Sdl3Platform.cpp)
target_link_libraries(knit_gallery PRIVATE Knit::retained Knit::opengl SDL3::SDL3)
knit_target_options(knit_gallery)
if(TARGET knit_yoga) # for --layout yoga
    target_link_libraries(knit_gallery PRIVATE Knit::yoga)
    target_compile_definitions(knit_gallery PRIVATE KNIT_GALLERY_HAVE_YOGA)
endif()
# The .kui / .css files from the source tree, so editing the sheet hot-reloads the running gallery.
target_compile_definitions(knit_gallery PRIVATE KNIT_GALLERY_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
# The gallery loads <exe dir>/fonts.
add_custom_command(TARGET knit_gallery POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:knit_gallery>/fonts
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${KNIT_FONT_DIR}/Inter-Regular.ttf ${KNIT_FONT_DIR}/Inter-SemiBold.ttf
        ${KNIT_FONT_DIR}/Inter-LICENSE.txt $<TARGET_FILE_DIR:knit_gallery>/fonts
    VERBATIM)

# Headless tests: the gallery's markup and behaviour driven with simulated input (no SDL).
if(KNIT_BUILD_TESTS)
    knit_fetch_doctest()
    add_executable(knit_gallery_tests tests/GalleryTests.cpp Gallery.cpp)
    target_link_libraries(knit_gallery_tests PRIVATE Knit::retained doctest::doctest)
    target_include_directories(knit_gallery_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/tests)
    target_compile_definitions(knit_gallery_tests PRIVATE KNIT_GALLERY_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    knit_target_options(knit_gallery_tests)
    knit_add_tests(knit_gallery_tests) # also knit_gallery_tests_yoga, with the Yoga layout engine
endif()
