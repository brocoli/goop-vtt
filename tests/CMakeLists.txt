file(GLOB_RECURSE TEST_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp"
)

add_executable(tests ${TEST_SOURCES})

target_link_libraries(tests PRIVATE
    Catch2::Catch2WithMain
    trompeloeil::trompeloeil
    unordered_dense::unordered_dense
    goop-foundation)

target_compile_features(tests PRIVATE cxx_std_26)

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(tests PRIVATE
        -Wall -Wextra -Wsuggest-override
        -fexceptions -frtti)
elseif(MSVC)
    target_compile_options(tests PRIVATE /W4 /EHsc /GR /utf-8)
    target_compile_definitions(tests PRIVATE _HAS_EXCEPTIONS=1)
endif()

include(Catch)
catch_discover_tests(tests)
