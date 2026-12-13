# knit_demo: an inspector-style UI from markup (.kui) + CSS, behaviour in C++, drawn with Knit::opengl.
add_executable(knit_demo main.cpp DemoUi.cpp Sdl3Platform.cpp)
target_link_libraries(knit_demo PRIVATE Knit::retained Knit::opengl SDL3::SDL3)
knit_target_options(knit_demo)
# demo.kui / demo.css from the source tree, so editing the sheet hot-reloads the running demo.
target_compile_definitions(knit_demo PRIVATE KNIT_DEMO_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
# The demo loads <exe dir>/fonts.
add_custom_command(TARGET knit_demo POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:knit_demo>/fonts
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${KNIT_FONT_DIR}/Inter-Regular.ttf ${KNIT_FONT_DIR}/Inter-SemiBold.ttf
        ${KNIT_FONT_DIR}/Inter-LICENSE.txt $<TARGET_FILE_DIR:knit_demo>/fonts
    VERBATIM)
