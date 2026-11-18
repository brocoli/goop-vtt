cmake_minimum_required(VERSION 4.0)

project(goop LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

# GoopVTT Foundation Library
add_library(goop-foundation INTERFACE)

target_compile_features(goop-foundation INTERFACE cxx_std_23)
target_include_directories(goop-foundation INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/lib/foundation>)

## make sure the virtual memory code is compatible in MSVC
if(MSVC)
    target_compile_definitions(goop-foundation INTERFACE WIN32_LEAN_AND_MEAN NOMINMAX)
endif()

## external dependencies
add_subdirectory(extern/fmt EXCLUDE_FROM_ALL)
target_link_libraries(goop-foundation INTERFACE fmt::fmt)

# GoopVTT Draft Executable
add_executable(${PROJECT_NAME} src/main.cpp)
target_compile_features(${PROJECT_NAME} PRIVATE cxx_std_23)

## external dependencies
find_package(Vulkan REQUIRED)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
add_subdirectory(extern/SDL EXCLUDE_FROM_ALL)
target_link_libraries(${PROJECT_NAME} PRIVATE
    SDL3::SDL3
    Vulkan::Vulkan
    goop-foundation)

## executable compiler options
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(${PROJECT_NAME} PRIVATE
        -Wall -Wextra -Wsuggest-override
        -fno-exceptions -fno-rtti)
    target_compile_definitions(${PROJECT_NAME} PRIVATE
        _LIBCPP_NO_EXCEPTIONS
        _GLIBCXX_NO_EXCEPTIONS)
elseif(MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE /W4 /EHs-c- /we4530)
    target_compile_definitions(${PROJECT_NAME} PRIVATE _HAS_EXCEPTIONS=0)
endif()

include(CTest)

if(BUILD_TESTING)
    set(CATCH_INSTALL_DOCS OFF)
    set(CATCH_INSTALL_EXTRAS OFF)

    add_subdirectory(extern/Catch2 EXCLUDE_FROM_ALL)
    add_subdirectory(extern/trompeloeil EXCLUDE_FROM_ALL)

    add_subdirectory(tests)
endif()