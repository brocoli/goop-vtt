cmake_minimum_Required(VERSION 4.0)

project(goop_vtt LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

# GoopVTT Foundation Library
add_library(goop_vtt-foundation INTERFACE)

target_compile_features(goop_vtt-foundation INTERFACE cxx_std_23)
target_include_directories(goop_vtt-foundation INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/lib/foundation>)

## force disable exceptions here and upstream
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(goop_vtt-foundation INTERFACE -fno-exceptions -fno-rtti)
    target_compile_definitions(goop_vtt-foundation INTERFACE _LIBCPP_NO_EXCEPTIONS _GLIBCXX_NO_EXCEPTIONS)
elseif(MSVC)
    target_compile_options(goop_vtt-foundation INTERFACE /EHs-c- /we4530)
    target_compile_definitions(goop_vtt-foundation INTERFACE
        _HAS_EXCEPTIONS=0
        WIN32_LEAN_AND_MEAN NOMINMAX) # also make sure the windows api is compatible
endif()

## external dependencies
add_subdirectory(extern/fmt)
target_link_libraries(goop_vtt-foundation INTERFACE fmt::fmt)

# GoopVTT Draft Executable
add_executable(goop_vtt-draft src/main.cpp)

target_compile_features(goop_vtt-draft PRIVATE cxx_std_23)
target_link_libraries(goop_vtt-draft PRIVATE goop_vtt-foundation)

## executable compiler options
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(goop_vtt-draft PRIVATE
        -Wall -Wextra -Wsuggest-override
        -fno-exceptions -fno-rtti)
    target_compile_definitions(goop_vtt-draft PRIVATE _LIBCPP_NO_EXCEPTIONS _GLIBCXX_NO_EXCEPTIONS)
elseif(MSVC)
    target_compile_options(goop_vtt-draft PRIVATE /W4 /EHs-c- /we4530)
    target_compile_definitions(goop_vtt-draft PRIVATE _HAS_EXCEPTIONS=0)
endif()
