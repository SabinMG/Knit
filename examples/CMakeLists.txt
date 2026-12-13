# Knit examples. They draw with Knit::opengl (backends/opengl) in an SDL3 window.

include(${PROJECT_SOURCE_DIR}/cmake/KnitSdl3.cmake)
knit_find_sdl3()

add_subdirectory(demo)
add_subdirectory(gallery)
add_subdirectory(photos)
add_subdirectory(files)
