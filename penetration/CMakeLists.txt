cmake_minimum_required(VERSION 3.25)

project(EuphoriaCrosshairNative VERSION 35.0.0 LANGUAGES CXX)

include(CTest)

if(NOT WIN32)
    message(FATAL_ERROR "This native probe targets the Windows CS2 client only.")
endif()
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Crosshair DLL supports x64 only.")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

add_library(crosshair_penetration SHARED src/crosshair.cpp)
target_include_directories(crosshair_penetration PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_definitions(crosshair_penetration PRIVATE CROSSHAIR_BUILD WIN32_LEAN_AND_MEAN NOMINMAX)

if(MSVC)
    target_compile_options(crosshair_penetration PRIVATE /W4 /permissive- /EHa /GS /sdl /utf-8 /guard:cf)
    target_link_options(crosshair_penetration PRIVATE /DYNAMICBASE /NXCOMPAT /GUARD:CF)
else()
    target_compile_options(crosshair_penetration PRIVATE -Wall -Wextra -Wpedantic)
endif()

set_target_properties(crosshair_penetration PROPERTIES
    OUTPUT_NAME "penetration"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib/$<CONFIG>"
)

if(BUILD_TESTING)
    add_executable(crosshair_tests tests/crosshair_tests.cpp)
    target_link_libraries(crosshair_tests PRIVATE crosshair_penetration)
    target_include_directories(crosshair_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
    if(MSVC)
        target_compile_options(crosshair_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    else()
        target_compile_options(crosshair_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    set_target_properties(crosshair_tests PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>"
    )
    add_test(NAME crosshair_native_tests COMMAND crosshair_tests)
endif()
