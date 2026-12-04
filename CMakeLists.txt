cmake_minimum_required(VERSION 4.4)

project(goop LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

# GoopVTT Foundation Library
add_library(goop-foundation INTERFACE)

target_compile_features(goop-foundation INTERFACE cxx_std_26)
target_include_directories(goop-foundation INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/lib/foundation>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/extern/constexpr-xxh3>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/extern/stb>)

## make sure the virtual memory code is compatible in MSVC
if(MSVC)
    target_compile_definitions(goop-foundation INTERFACE WIN32_LEAN_AND_MEAN NOMINMAX)
endif()

## external dependencies
target_compile_definitions(goop-foundation INTERFACE DAW_JSON_ENABLE_FULL_RVO)

block(SCOPE_FOR DIAGNOSTICS)
    cmake_diagnostic(SET CMD_DEPRECATED IGNORE)
    add_subdirectory(extern/cwalk SYSTEM EXCLUDE_FROM_ALL)
    add_subdirectory(extern/daw_json_link SYSTEM EXCLUDE_FROM_ALL)
    add_subdirectory(extern/fmt SYSTEM EXCLUDE_FROM_ALL)
    add_subdirectory(extern/unordered_dense SYSTEM EXCLUDE_FROM_ALL)
endblock()

target_link_libraries(goop-foundation INTERFACE
    cwalk
    daw::daw-json-link
    fmt::fmt
    unordered_dense::unordered_dense)

# GoopVTT Draft Executable
file(GLOB_RECURSE GOOP_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp)

add_executable(${PROJECT_NAME} ${GOOP_SOURCES})

target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_compile_features(${PROJECT_NAME} PRIVATE cxx_std_26)

## suppress known bug in std::inplace_vector
set_source_files_properties(src/goop/app/application.cpp PROPERTIES
    COMPILE_OPTIONS "-Wno-deprecated-declarations"
)
set_source_files_properties(src/goop/app/gfx/vulkan_backend.cpp PROPERTIES
    COMPILE_OPTIONS "-Wno-deprecated-declarations"
)

## external dependencies
find_package(Vulkan REQUIRED COMPONENTS shaderc_combined glslang SPIRV-Tools)

set(GLM_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(TINYGLTF_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(TINYGLTF_BUILD_LOADER_EXAMPLE OFF CACHE BOOL "" FORCE)

add_library(tinygltf INTERFACE)
target_include_directories(tinygltf SYSTEM INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/extern/tinygltf)

block(SCOPE_FOR DIAGNOSTICS)
    cmake_diagnostic(SET CMD_DEPRECATED IGNORE)
    add_subdirectory(extern/glm SYSTEM EXCLUDE_FROM_ALL)
    add_subdirectory(extern/SDL SYSTEM EXCLUDE_FROM_ALL)
    add_subdirectory(extern/volk SYSTEM EXCLUDE_FROM_ALL)
    add_subdirectory(extern/vma SYSTEM EXCLUDE_FROM_ALL)
endblock()

target_link_libraries(${PROJECT_NAME} PRIVATE
    goop-foundation
    GPUOpen::VulkanMemoryAllocator
    glm::glm
    SDL3::SDL3
    SPIRV-Tools-opt
    tinygltf
    volk::volk
    Vulkan::Headers
    Vulkan::shaderc_combined
    Vulkan::glslang
    Vulkan::SPIRV-Tools)

target_compile_definitions(${PROJECT_NAME} PRIVATE
    VMA_STATIC_VULKAN_FUNCTIONS=0
    VMA_DYNAMIC_VULKAN_FUNCTIONS=1
    GLM_FORCE_RADIANS
    GLM_FORCE_DEPTH_ZERO_TO_ONE)

if(TARGET SDL3-static)
    target_compile_options(SDL3-static PRIVATE -w)
endif()

if(TARGET volk)
    target_compile_options(volk PRIVATE -w)
endif()

set_source_files_properties(
    src/goop/config/config.cpp PROPERTIES COMPILE_OPTIONS "-Wno-Wc23-extensions")

## executable compiler options
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(${PROJECT_NAME} PRIVATE
        -Wall -Wextra -Wsuggest-override
        -fno-exceptions -fno-rtti
        --embed-dir=${CMAKE_CURRENT_SOURCE_DIR}/config)
    target_compile_definitions(${PROJECT_NAME} PRIVATE
        _LIBCPP_NO_EXCEPTIONS
        _GLIBCXX_NO_EXCEPTIONS)
elseif(MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE /W4 /EHs-c- /we4530 /utf-8)
    target_compile_definitions(${PROJECT_NAME} PRIVATE _HAS_EXCEPTIONS=0)
    target_link_options(${PROJECT_NAME} PRIVATE /STACK:8388608) # 8MB homogenize with other platforms
endif()

## test support
include(CTest)

if(BUILD_TESTING)
    set(CATCH_INSTALL_DOCS OFF)
    set(CATCH_INSTALL_EXTRAS OFF)

    add_subdirectory(extern/Catch2 SYSTEM EXCLUDE_FROM_ALL)
    add_subdirectory(extern/trompeloeil SYSTEM EXCLUDE_FROM_ALL)

    add_subdirectory(tests)
endif()
