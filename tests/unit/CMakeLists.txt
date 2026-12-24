add_executable(pe_tests
    test_main.c
    helpers.c
    nist.c
    test_diag.c
    test_lang.c
    test_model.c
    test_tape.c
    test_sym.c
    test_csv.c
    test_table.c
    test_bind.c
    test_linalg.c
    test_fit.c
    test_nist.c
    test_stats.c
    test_bootstrap.c
    test_job.c
    test_columns.c
    test_likelihood.c
    test_session.c
    test_examples.c
    test_highlight.c
    test_math.c
    test_help.c
    test_import.c
    test_project.c
    test_plotdata.c
    test_json.c
    test_engine.c
    test_raster.c
    test_image.c
    test_touch.c
)
target_include_directories(pe_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(pe_tests PRIVATE pe_engine pe_plot pe_session pe_core pe_sym unity::framework)
target_compile_definitions(pe_tests PRIVATE PE_TEST_DATA="${CMAKE_SOURCE_DIR}/tests/data")
pe_set_warnings(pe_tests)

add_test(NAME pe.generic COMMAND ${CMAKE_COMMAND} -DROOT=${CMAKE_SOURCE_DIR} -P ${CMAKE_CURRENT_SOURCE_DIR}/generic.cmake)

if(EMSCRIPTEN)
    # NODERAWFS lets the tests read the same fixtures as the native build.
    target_link_options(pe_tests PRIVATE -sENVIRONMENT=node -sNODERAWFS=1 -sALLOW_MEMORY_GROWTH=1
        -sSTACK_SIZE=1MB -sEXIT_RUNTIME=1)
    add_test(NAME pe.unit COMMAND node ${CMAKE_SOURCE_DIR}/tests/wasm/run.mjs $<TARGET_FILE:pe_tests>)
    file(GLOB mcp_tests CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/tests/mcp/*.test.mjs)
    add_test(NAME pe.mcp COMMAND node --test ${mcp_tests})
    set_tests_properties(pe.mcp PROPERTIES ENVIRONMENT PE_MCP_DIR=${CMAKE_BINARY_DIR}/mcp)
    if(PE_APP)
        add_executable(pe_make_job ${CMAKE_SOURCE_DIR}/tests/web/make_job.c helpers.c nist.c)
        pe_set_warnings(pe_make_job)
        target_include_directories(pe_make_job PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
        target_compile_definitions(pe_make_job PRIVATE PE_TEST_DATA="${CMAKE_SOURCE_DIR}/tests/data")
        target_link_libraries(pe_make_job PRIVATE pe_sym pe_core unity::framework)
        target_link_options(pe_make_job PRIVATE -sENVIRONMENT=node -sNODERAWFS=1 -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=1MB -sEXIT_RUNTIME=1)
        add_test(NAME pe.worker COMMAND node --test ${CMAKE_SOURCE_DIR}/tests/web/worker.test.mjs)
        set_tests_properties(pe.worker PROPERTIES ENVIRONMENT "PE_WEB_DIR=${CMAKE_BINARY_DIR};PE_MAKE_JOB=$<TARGET_FILE:pe_make_job>")
    endif()
    # With the official client, once it is there: npm ci --prefix tests/mcp/official
    if(EXISTS ${CMAKE_SOURCE_DIR}/tests/mcp/official/node_modules)
        add_test(NAME pe.mcp.official COMMAND node --test ${CMAKE_SOURCE_DIR}/tests/mcp/official/client.test.mjs)
        set_tests_properties(pe.mcp.official PROPERTIES ENVIRONMENT PE_MCP_DIR=${CMAKE_BINARY_DIR}/mcp)
    endif()
else()
    add_test(NAME pe.unit COMMAND pe_tests)

    # Simulated data sets: do 95% intervals hold the truth 95% of the time?
    add_executable(pe_slow_coverage slow_coverage.c helpers.c nist.c)
    pe_set_warnings(pe_slow_coverage)
    target_include_directories(pe_slow_coverage PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(pe_slow_coverage PRIVATE PE_TEST_DATA="${CMAKE_SOURCE_DIR}/tests/data")
    target_link_libraries(pe_slow_coverage PRIVATE pe_sym pe_core unity::framework)
    foreach(kind line decay columns)
        add_test(NAME pe.coverage.${kind} COMMAND pe_slow_coverage ${kind})
        set_tests_properties(pe.coverage.${kind} PROPERTIES LABELS slow)
    endforeach()

    add_executable(pe_slow_likelihood slow_likelihood.c helpers.c nist.c)
    pe_set_warnings(pe_slow_likelihood)
    target_include_directories(pe_slow_likelihood PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(pe_slow_likelihood PRIVATE PE_TEST_DATA="${CMAKE_SOURCE_DIR}/tests/data")
    target_link_libraries(pe_slow_likelihood PRIVATE pe_sym pe_core unity::framework)
    foreach(kind normal lognormal gamma)
        add_test(NAME pe.likelihood.${kind} COMMAND pe_slow_likelihood ${kind})
        set_tests_properties(pe.likelihood.${kind} PROPERTIES LABELS slow)
    endforeach()

    add_executable(pe_slow_bootstrap slow_bootstrap.c helpers.c nist.c)
    pe_set_warnings(pe_slow_bootstrap)
    target_include_directories(pe_slow_bootstrap PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(pe_slow_bootstrap PRIVATE PE_TEST_DATA="${CMAKE_SOURCE_DIR}/tests/data")
    target_link_libraries(pe_slow_bootstrap PRIVATE pe_sym pe_core unity::framework)
    foreach(kind line curved gamma)
        add_test(NAME pe.bootstrap.${kind} COMMAND pe_slow_bootstrap ${kind})
        set_tests_properties(pe.bootstrap.${kind} PROPERTIES LABELS slow)
    endforeach()

    # The same tests with memory and undefined-behaviour checks. Our sources are compiled again;
    # SymEngine is reused as it is.
    get_target_property(core_sources pe_core SOURCES)
    get_target_property(sym_sources pe_sym SOURCES)
    get_target_property(session_sources pe_session SOURCES)
    list(TRANSFORM session_sources PREPEND ${CMAKE_SOURCE_DIR}/ REGEX "^src/")
    get_target_property(engine_sources pe_engine SOURCES)
    list(TRANSFORM engine_sources PREPEND ${CMAKE_SOURCE_DIR}/)
    get_target_property(plot_sources pe_plot SOURCES)
    list(TRANSFORM plot_sources PREPEND ${CMAKE_SOURCE_DIR}/ REGEX "^src/")
    get_target_property(test_sources pe_tests SOURCES)
    get_target_property(sym_includes pe_sym INCLUDE_DIRECTORIES)
    list(TRANSFORM core_sources PREPEND ${CMAKE_SOURCE_DIR}/)
    list(TRANSFORM sym_sources PREPEND ${CMAKE_SOURCE_DIR}/)
    add_executable(pe_tests_sanitized ${core_sources} ${sym_sources} ${session_sources} ${engine_sources} ${plot_sources} ${test_sources})
    target_include_directories(pe_tests_sanitized PRIVATE ${CMAKE_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR})
    target_include_directories(pe_tests_sanitized SYSTEM PRIVATE ${sym_includes})
    target_compile_definitions(pe_tests_sanitized PRIVATE PE_TEST_DATA="${CMAKE_SOURCE_DIR}/tests/data"
        PE_VERSION="${PROJECT_VERSION}")
    target_compile_options(pe_tests_sanitized PRIVATE -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all)
    target_link_options(pe_tests_sanitized PRIVATE -fsanitize=address,undefined)
    target_link_libraries(pe_tests_sanitized PRIVATE pe_imgui symengine unity::framework m)
    add_test(NAME pe.sanitized COMMAND pe_tests_sanitized)
endif()
