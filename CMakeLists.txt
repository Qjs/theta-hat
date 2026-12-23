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

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(PeWarnings)
include(PeEmbed)

if(EMSCRIPTEN)
    # SymEngine reports failures with C++ exceptions, which src/sym catches.
    add_compile_options(-fwasm-exceptions)
    add_link_options(-fwasm-exceptions)
endif()

# ---- core: portable C99, no SDL, browser or file access --------------------
add_library(pe_core STATIC
    src/core/diag.c
    src/core/number.c
    src/core/lang.c
    src/core/model.c
    src/core/tape.c
    src/core/csv.c
    src/core/table.c
    src/core/bind.c
    src/core/linalg.c
    src/core/fit.c
    src/core/stats.c
)
target_include_directories(pe_core PUBLIC src)
set_target_properties(pe_core PROPERTIES C_STANDARD 99)
if(NOT EMSCRIPTEN)
    target_link_libraries(pe_core PUBLIC m)
endif()
pe_set_warnings(pe_core)

# ---- SymEngine -------------------------------------------------------------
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

# ---- session: application state without a window ---------------------------
set(PE_EXAMPLES exponential-decay michaelis-menten arrhenius heat-inactivation)
set(example_dir ${CMAKE_CURRENT_BINARY_DIR}/examples)
set(example_sources ${example_dir}/examples.c)
set(example_externs "")
set(example_rows "")
foreach(name ${PE_EXAMPLES})
    string(MAKE_C_IDENTIFIER "pe_example_${name}" id)
    foreach(part model.txt data.csv params.csv)
        get_filename_component(short ${part} NAME_WE)
        pe_embed_file(${CMAKE_CURRENT_SOURCE_DIR}/examples/${name}/${part} ${id}_${short} ${example_dir}/${id}_${short}.c)
        list(APPEND example_sources ${example_dir}/${id}_${short}.c)
        string(APPEND example_externs "extern const unsigned char ${id}_${short}[];\nextern const unsigned int ${id}_${short}_size;\n")
    endforeach()
    string(APPEND example_rows "    {\"${name}.csv\", ${id}_model, ${id}_data, ${id}_params, &${id}_model_size, &${id}_data_size, &${id}_params_size},\n")
endforeach()
list(LENGTH PE_EXAMPLES example_count)
file(CONFIGURE OUTPUT ${example_dir}/examples.c @ONLY CONTENT
"/* Generated from examples/ */
#include \"examples.h\"
@example_externs@const PeExample pe_examples[] = {
@example_rows@};
const int pe_examples_count = @example_count@;
")

add_library(pe_session STATIC src/session.c ${example_sources})
set_target_properties(pe_session PROPERTIES C_STANDARD 99)
target_link_libraries(pe_session PUBLIC pe_core PRIVATE pe_sym)
pe_set_warnings(pe_session)

include(CTest)
if(BUILD_TESTING)
    add_subdirectory(external/Unity EXCLUDE_FROM_ALL SYSTEM)
    target_compile_definitions(unity PUBLIC UNITY_INCLUDE_DOUBLE)
    add_subdirectory(tests/unit)
endif()
