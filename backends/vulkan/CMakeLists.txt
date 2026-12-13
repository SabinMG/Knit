# Knit::vulkan — draws knit::DrawData with Vulkan 1.3 dynamic rendering.
# Optional (KNIT_BUILD_VULKAN_BACKEND). The core library never links Vulkan.
#
# Function loading: by default links the Vulkan loader (find_package(Vulkan)). With
# KNIT_VULKAN_USE_VOLK=ON it uses an existing `volk` target instead (as RenderEngine does); the
# application then owns volkInitialize / volkLoadInstance / volkLoadDevice.

add_library(knit_vulkan STATIC src/Renderer.cpp)
add_library(Knit::vulkan ALIAS knit_vulkan)
set_target_properties(knit_vulkan PROPERTIES EXPORT_NAME vulkan OUTPUT_NAME knit_vulkan POSITION_INDEPENDENT_CODE ON)
target_include_directories(knit_vulkan
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/shaders) # embedded SPIR-V (*.inl)
target_link_libraries(knit_vulkan PUBLIC knit_core)

if(KNIT_VULKAN_USE_VOLK)
    if(NOT TARGET volk)
        message(FATAL_ERROR "KNIT_VULKAN_USE_VOLK=ON needs a `volk` target defined before Knit")
    endif()
    target_link_libraries(knit_vulkan PUBLIC volk)
    target_compile_definitions(knit_vulkan PUBLIC KNIT_VULKAN_USE_VOLK VK_NO_PROTOTYPES)
else()
    find_package(Vulkan REQUIRED)
    target_link_libraries(knit_vulkan PUBLIC Vulkan::Vulkan)
endif()
knit_target_options(knit_vulkan)

if(KNIT_INSTALL AND NOT KNIT_VULKAN_USE_VOLK)
    install(TARGETS knit_vulkan EXPORT KnitTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR})
    install(DIRECTORY include/knit/vulkan DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/knit)
endif()
