cmake_minimum_required(VERSION 3.25)

project(theta_hat VERSION 0.1.0 LANGUAGES C CXX)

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
    src/core/bootstrap.c
    src/core/job.c
    src/core/likelihood.c
    src/core/compare.c
    src/core/highlight.c
    src/core/math.c
    src/core/helptext.c
    src/core/plotdata.c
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
set(PE_EXAMPLES exponential-decay michaelis-menten arrhenius heat-inactivation time-to-failure)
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

set(help_dir ${CMAKE_CURRENT_BINARY_DIR}/help)
pe_embed_file(${CMAKE_CURRENT_SOURCE_DIR}/help/data-format.md pe_help_data_format ${help_dir}/data_format.c)
pe_embed_file(${CMAKE_CURRENT_SOURCE_DIR}/help/model-language.md pe_help_model_language ${help_dir}/model_language.c)

add_library(pe_session STATIC src/session.c src/report.c src/text.c src/import.c src/project.c src/touch.c ${example_sources} ${help_dir}/data_format.c
    ${help_dir}/model_language.c)
set_target_properties(pe_session PROPERTIES C_STANDARD 99)
target_link_libraries(pe_session PUBLIC pe_core PRIVATE pe_sym)
pe_set_warnings(pe_session)

# ---- charts: Dear ImGui and ImPlot, no window needed --------------------------
set(CIMGUI_DIR ${CMAKE_CURRENT_SOURCE_DIR}/external/cimgui)
set(CIMPLOT_DIR ${CMAKE_CURRENT_SOURCE_DIR}/external/cimplot)
set(IMGUI_DIR ${CIMGUI_DIR}/imgui)
add_library(pe_imgui STATIC
    ${CIMGUI_DIR}/cimgui.cpp
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/imgui_demo.cpp
    ${CIMPLOT_DIR}/cimplot.cpp
    ${CIMPLOT_DIR}/implot/implot.cpp
    ${CIMPLOT_DIR}/implot/implot_items.cpp
    ${CIMPLOT_DIR}/implot/implot_demo.cpp
)
target_include_directories(pe_imgui SYSTEM PUBLIC ${CIMGUI_DIR} ${IMGUI_DIR} ${IMGUI_DIR}/backends ${CIMPLOT_DIR}
    ${CIMPLOT_DIR}/implot)
target_compile_definitions(pe_imgui PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS=1)

set(font_dir ${CMAKE_CURRENT_BINARY_DIR}/generated)
pe_embed_file(${IMGUI_DIR}/misc/fonts/Karla-Regular.ttf pe_font_body ${font_dir}/font_body.c)
pe_embed_file(${IMGUI_DIR}/misc/fonts/Roboto-Medium.ttf pe_font_title ${font_dir}/font_title.c)
pe_embed_file(${IMGUI_DIR}/misc/fonts/Cousine-Regular.ttf pe_font_mono ${font_dir}/font_mono.c)
add_library(pe_plot STATIC src/plot/chart.c src/plot/refits.c src/plot/spread.c src/plot/image.c src/plot/raster.c src/ui/theme.c ${font_dir}/font_body.c ${font_dir}/font_title.c
    ${font_dir}/font_mono.c)
target_include_directories(pe_plot PUBLIC src)
target_link_libraries(pe_plot PUBLIC pe_session pe_imgui)
pe_set_warnings(pe_plot)

set(PE_MATH_FONTS roman Main-Regular italic Math-Italic tall Size2-Regular tallest Size4-Regular)
set(math_font_sources "")
while(PE_MATH_FONTS)
    list(POP_FRONT PE_MATH_FONTS id file)
    pe_embed_file(${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/KaTeX_${file}.ttf pe_font_math_${id} ${font_dir}/font_math_${id}.c)
    list(APPEND math_font_sources ${font_dir}/font_math_${id}.c)
endwhile()
pe_embed_file(${CMAKE_CURRENT_SOURCE_DIR}/assets/logo/theta-hat.bmp pe_window_icon ${font_dir}/window_icon.c)

# ---- engine: the session behind a few plain functions, for programs ----------
add_library(pe_engine STATIC src/engine/json.c src/engine/engine.c)
set_target_properties(pe_engine PROPERTIES C_STANDARD 99)
target_link_libraries(pe_engine PUBLIC pe_session PRIVATE pe_plot)
target_compile_definitions(pe_engine PRIVATE PE_VERSION="${PROJECT_VERSION}")
pe_set_warnings(pe_engine)

# ---- MCP server: the engine as a module for Node, and the program around it ---
if(EMSCRIPTEN)
    set(mcp_dir ${CMAKE_CURRENT_BINARY_DIR}/mcp)
    add_executable(pe-engine src/engine/wasm.c)
    pe_set_warnings(pe-engine)
    target_link_libraries(pe-engine PRIVATE pe_engine)
    set(mcp_calls new free model file load param point point_value fit bootstrap chart_json check_json fit_json predict_json help version)
    list(TRANSFORM mcp_calls PREPEND _pe_engine_)
    list(JOIN mcp_calls "," mcp_exports)
    set_target_properties(pe-engine PROPERTIES SUFFIX ".mjs" RUNTIME_OUTPUT_DIRECTORY ${mcp_dir})
    target_link_options(pe-engine PRIVATE
        -sENVIRONMENT=node -sMODULARIZE=1 -sEXPORT_ES6=1 -sFILESYSTEM=0 -sALLOW_MEMORY_GROWTH=1 -sMAXIMUM_MEMORY=512MB
        -sSTACK_SIZE=1MB -sEXPORTED_FUNCTIONS=_malloc,_free,${mcp_exports}
        -sEXPORTED_RUNTIME_METHODS=UTF8ToString,HEAPU8)

    file(GLOB mcp_sources CONFIGURE_DEPENDS mcp/*.mjs mcp/package.json)
    set(mcp_licences
        Theta-hat LICENSE SymEngine external/symengine/LICENSE cimgui external/cimgui/LICENSE Dear-ImGui external/cimgui/imgui/LICENSE.txt
        cimplot external/cimplot/LICENSE ImPlot external/cimplot/implot/LICENSE fonts-OFL docs/licences/fonts-OFL.txt
        Emscripten ${EMSCRIPTEN_ROOT_PATH}/LICENSE musl ${EMSCRIPTEN_ROOT_PATH}/system/lib/libc/musl/COPYRIGHT
        # Holds the whole Apache License 2.0, which Roboto needs too.
        libcxx-and-Apache-2.0 ${EMSCRIPTEN_ROOT_PATH}/system/lib/libcxx/LICENSE.TXT)
    set(mcp_copies "")
    foreach(file ${mcp_sources})
        get_filename_component(name ${file} NAME)
        add_custom_command(OUTPUT ${mcp_dir}/${name} DEPENDS ${file} COMMAND ${CMAKE_COMMAND} -E copy ${file} ${mcp_dir}/${name})
        list(APPEND mcp_copies ${mcp_dir}/${name})
    endforeach()
    while(mcp_licences)
        list(POP_FRONT mcp_licences name file)
        configure_file(${file} ${mcp_dir}/licences/${name}.txt COPYONLY)
    endwhile()
    configure_file(docs/third-party.md ${mcp_dir}/licences/third-party.md COPYONLY)
    # Boost is downloaded while building, so its text can only be copied afterwards.
    add_custom_target(pe-mcp ALL DEPENDS ${mcp_copies} COMMAND ${CMAKE_COMMAND} -E copy
        ${PE_SYMENGINE_BUILD}/boost_multiprecision-prefix/src/boost_multiprecision/LICENSE ${mcp_dir}/licences/Boost.txt)
    add_dependencies(pe-mcp pe-engine)
endif()

# ---- window: cimgui, cimplot, SDL3 and OpenGL -------------------------------
option(PE_APP "Build the app itself, not only the tests" ON)
if(PE_APP)
    add_library(pe_sdl INTERFACE)
    if(EMSCRIPTEN)
        target_compile_options(pe_sdl INTERFACE --use-port=sdl3)
        target_link_options(pe_sdl INTERFACE --use-port=sdl3)
    else()
        find_package(SDL3 CONFIG REQUIRED)
        find_package(OpenGL REQUIRED)
        target_link_libraries(pe_sdl INTERFACE SDL3::SDL3 OpenGL::GL)
    endif()

    add_library(pe_imgui_window STATIC
        ${CIMGUI_DIR}/cimgui_impl.cpp
        ${IMGUI_DIR}/backends/imgui_impl_sdl3.cpp
        ${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp
    )
    target_compile_definitions(pe_imgui_window PUBLIC CIMGUI_USE_SDL3 CIMGUI_USE_OPENGL3)
    # The backends need C linkage so cimgui_impl.h can call them from C.
    target_compile_definitions(pe_imgui_window PRIVATE "IMGUI_IMPL_API=extern \"C\"")
    if(EMSCRIPTEN)
        target_compile_definitions(pe_imgui_window PUBLIC IMGUI_IMPL_OPENGL_ES3)
    endif()
    target_link_libraries(pe_imgui_window PUBLIC pe_imgui pe_sdl)

    add_executable(theta-hat
        src/main.c
        src/ui/app.c
        src/ui/data_pane.c
        src/ui/editor.c
        src/ui/fingers.c
        src/ui/help.c
        src/ui/import_preview.c
        src/ui/math.c
        src/ui/params_pane.c
        src/ui/plots.c
        src/ui/status_pane.c
        src/platform/files.c
        src/platform/helpers.c
        ${math_font_sources}
    )
    target_link_libraries(theta-hat PRIVATE pe_plot pe_session pe_core pe_imgui_window pe_sdl)
    pe_set_warnings(theta-hat)
    target_compile_definitions(theta-hat PRIVATE PE_VERSION="${PROJECT_VERSION}")
    if(NOT EMSCRIPTEN)
        target_sources(theta-hat PRIVATE ${font_dir}/window_icon.c) # the web page has its own icon
    endif()
    if(EMSCRIPTEN)
        set(shell ${CMAKE_CURRENT_BINARY_DIR}/generated/shell.html)
        set(logo ${CMAKE_CURRENT_SOURCE_DIR}/assets/logo/theta-hat.svg)
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${logo})
        file(READ ${logo} PE_LOGO)
        configure_file(web/shell.html ${shell} @ONLY) # puts the logo into the page
        set_target_properties(theta-hat PROPERTIES SUFFIX ".html" LINK_DEPENDS ${shell})
        target_link_options(theta-hat PRIVATE
            -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=1MB -sENVIRONMENT=web
            -sEXPORTED_FUNCTIONS=_main,_malloc,_free
            -sEXPORTED_RUNTIME_METHODS=UTF8ToString,HEAPU8
            --shell-file=${shell})

        # Web workers for the bootstrap: only the numerical core, in files of its own.
        add_executable(theta-hat-worker src/platform/worker.c)
        target_link_libraries(theta-hat-worker PRIVATE pe_core)
        pe_set_warnings(theta-hat-worker)
        set_target_properties(theta-hat-worker PROPERTIES SUFFIX ".js" LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/web/worker.js)
        target_link_options(theta-hat-worker PRIVATE --no-entry -sENVIRONMENT=worker -sFILESYSTEM=0 -sALLOW_MEMORY_GROWTH=1
            -sSTACK_SIZE=1MB -sEXPORTED_FUNCTIONS=_malloc,_free -sEXPORTED_RUNTIME_METHODS=HEAPU8
            --pre-js=${CMAKE_CURRENT_SOURCE_DIR}/web/worker.js)
        add_dependencies(theta-hat theta-hat-worker)
    endif()
endif()

include(CTest)
if(BUILD_TESTING)
    add_subdirectory(external/Unity EXCLUDE_FROM_ALL SYSTEM)
    target_compile_definitions(unity PUBLIC UNITY_INCLUDE_DOUBLE)
    add_subdirectory(tests/unit)
endif()
