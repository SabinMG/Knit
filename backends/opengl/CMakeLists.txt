# Knit::opengl — draws knit::DrawData with OpenGL 3.3 core or OpenGL ES 3.0.
# No dependencies: GL functions are loaded at runtime through the loader the app passes in
# (e.g. SDL_GL_GetProcAddress), so nothing links libGL, glad or GLEW.

add_library(knit_opengl STATIC src/Renderer.cpp)
add_library(Knit::opengl ALIAS knit_opengl)
set_target_properties(knit_opengl PROPERTIES EXPORT_NAME opengl OUTPUT_NAME knit_opengl POSITION_INDEPENDENT_CODE ON)
target_include_directories(knit_opengl
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_link_libraries(knit_opengl PUBLIC knit_core)
knit_target_options(knit_opengl)

if(KNIT_INSTALL)
    install(TARGETS knit_opengl EXPORT KnitTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR})
    install(DIRECTORY include/knit/opengl DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/knit)
endif()
