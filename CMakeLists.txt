cmake_minimum_required(VERSION 3.25)

project(parameter_estimation VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(PE_WARNINGS_AS_ERRORS "Treat this project's warnings as errors" OFF)
option(PE_SANITIZE "Build with address and undefined-behaviour checks" OFF)
option(PE_CORE_ONLY "Skip SymEngine and the UI" OFF)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(PeWarnings)
include(PeEmbed)

if(EMSCRIPTEN)
    # SymEngine reports failures with C++ exceptions, which src/sym catches.
    add_compile_options(-fwasm-exceptions)
    add_link_options(-fwasm-exceptions)
endif()
if(PE_SANITIZE)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()

# ---- core: portable C99, no SDL, browser or file access --------------------
add_library(pe_core STATIC
    src/core/diag.c
    src/core/number.c
    src/core/lang.c
    src/core/model.c
    src/core/tape.c
)
target_include_directories(pe_core PUBLIC src)
set_target_properties(pe_core PROPERTIES C_STANDARD 99)
if(NOT EMSCRIPTEN)
    target_link_libraries(pe_core PUBLIC m)
endif()
pe_set_warnings(pe_core)

# ---- SymEngine -------------------------------------------------------------
if(NOT PE_CORE_ONLY)
    set(INTEGER_CLASS boostmp CACHE STRING "" FORCE)
    set(USE_SYSTEM_BOOSTMP no CACHE BOOL "" FORCE)
    set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(BUILD_BENCHMARKS OFF CACHE BOOL "" FORCE)
    set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
    set(WITH_SYMENGINE_THREAD_SAFE OFF CACHE BOOL "" FORCE)
    add_subdirectory(external/symengine EXCLUDE_FROM_ALL SYSTEM)

    add_library(pe_sym STATIC src/sym/sym.cpp)
    set(PE_SYMENGINE_BUILD ${CMAKE_CURRENT_BINARY_DIR}/external/symengine)
    target_include_directories(pe_sym SYSTEM PRIVATE external/symengine ${PE_SYMENGINE_BUILD}
        ${PE_SYMENGINE_BUILD}/boost_multiprecision/include)
    target_link_libraries(pe_sym PUBLIC pe_core PRIVATE symengine)
    pe_set_warnings(pe_sym)
endif()

include(CTest)
if(BUILD_TESTING)
    add_subdirectory(external/Unity EXCLUDE_FROM_ALL SYSTEM)
    target_compile_definitions(unity PUBLIC UNITY_INCLUDE_DOUBLE)
    add_subdirectory(tests/unit)
endif()
