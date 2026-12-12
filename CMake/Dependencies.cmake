include(FetchContent)
function(strata_dependency name repository revision hash)
    FetchContent_Declare(${name}
        URL "https://codeload.github.com/${repository}/tar.gz/${revision}"
        URL_HASH "SHA256=${hash}" ${ARGN})
endfunction()

set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(NVRHI_BUILD_SHARED OFF CACHE BOOL "" FORCE)
set(GLFW_LIBRARY_TYPE STATIC CACHE STRING "" FORCE)
set(GLFW_BUILD_DOCS OFF)
set(GLFW_BUILD_TESTS OFF)
set(GLFW_BUILD_EXAMPLES OFF)
set(GLFW_INSTALL OFF)
# X11 is also available on Wayland desktops via XWayland.
option(GLFW_BUILD_WAYLAND "Build native Wayland support in addition to X11" OFF)
set(GLM_BUILD_LIBRARY OFF CACHE BOOL "" FORCE)
set(JSON_BuildTests OFF)
set(NVRHI_WITH_DX12 OFF CACHE BOOL "" FORCE)
set(NVRHI_INSTALL OFF CACHE BOOL "" FORCE)
set(VULKAN_HEADERS_ENABLE_INSTALL OFF)
set(VULKAN_HEADERS_ENABLE_TESTS OFF)

strata_dependency(headers KhronosGroup/Vulkan-Headers v1.4.352 4850909d22a8a9767c27daea2b972e49d7c298560573d5b6221ee50db9bf49db)
strata_dependency(glfw glfw/glfw 3.4 c038d34200234d071fae9345bc455e4a8f2f544ab60150765d7704e08f3dac01)
strata_dependency(glm g-truc/glm 1.0.1 9f3174561fd26904b23f0db5e560971cbf9b3cbda0b280f04d5c379d03bf234c)
strata_dependency(json nlohmann/json v3.12.0 4b92eb0c06d10683f7447ce9406cb97cd4b453be18d7279320f7b2f025c10187)
strata_dependency(stb nothings/stb 21866938dc8288aec83f31bb02e655a0d3847cd7 53acae7521c3456309e5ca44a738819040e2c458b1a8e808d2950abbea5e146c)
strata_dependency(cgltf jkuhlmann/cgltf v1.15 84e352092e5cd6aab7f66de62ddb66beb5e6f18d412ca9d12950d7a55bfef25a SOURCE_SUBDIR headers-only)
strata_dependency(nvrhi NVIDIA-RTX/NVRHI 648f745142a929a1a61c91799a3be1f6969bbcf8 acde87c5a72199eae1335df8c2e421c3ca59cebbf240dd86282274d0e758a9ce)
FetchContent_MakeAvailable(headers glfw glm json stb cgltf nvrhi)
set(Vulkan_INCLUDE_DIR "${headers_SOURCE_DIR}/include")
find_package(Vulkan REQUIRED COMPONENTS glslc)
# Vulkan-Hpp is expensive to parse for each backend translation unit.
target_precompile_headers(nvrhi_vk PRIVATE "${nvrhi_SOURCE_DIR}/src/vulkan/vulkan-backend.h")

if(STRATA_EDITOR)
    strata_dependency(imgui ocornut/imgui v1.91.9b 8e1bbc76c71d74fef2fb85db7e7ca8eba13d6a86623c54992b60162db554ffdb)
    strata_dependency(imguizmo CedricGuillemet/ImGuizmo 5b473bc30438dc128520b90b688745bca85c4a91 a266af89749e7098a5c54c93da2ef03631963bf1f6bd5cb4433e39f5dd0fd17c SOURCE_SUBDIR sources-only)
    FetchContent_MakeAvailable(imgui imguizmo)
    add_library(StrataImGui STATIC
        ${imgui_SOURCE_DIR}/imgui.cpp ${imgui_SOURCE_DIR}/imgui_draw.cpp
        ${imgui_SOURCE_DIR}/imgui_widgets.cpp ${imgui_SOURCE_DIR}/imgui_tables.cpp
        ${imgui_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp
        ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp ${imgui_SOURCE_DIR}/backends/imgui_impl_vulkan.cpp
        ${imguizmo_SOURCE_DIR}/src/ImGuizmo.cpp)
    target_include_directories(StrataImGui SYSTEM PUBLIC ${imgui_SOURCE_DIR} ${imguizmo_SOURCE_DIR}/src)
    target_link_libraries(StrataImGui PUBLIC glfw Vulkan::Headers Vulkan::Vulkan)
    target_compile_definitions(StrataImGui PRIVATE GLFW_INCLUDE_NONE)
endif()
