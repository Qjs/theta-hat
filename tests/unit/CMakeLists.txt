add_executable(pe_tests
    test_main.c
    test_diag.c
    test_lang.c
    test_model.c
    test_tape.c
    test_sym.c
)
target_include_directories(pe_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(pe_tests PRIVATE pe_core pe_sym unity::framework)
target_compile_definitions(pe_tests PRIVATE PE_TEST_DATA="${CMAKE_SOURCE_DIR}/tests/data")
pe_set_warnings(pe_tests)

if(EMSCRIPTEN)
    # NODERAWFS lets the tests read the same fixtures as the native build.
    target_link_options(pe_tests PRIVATE -sENVIRONMENT=node -sNODERAWFS=1 -sALLOW_MEMORY_GROWTH=1
        -sSTACK_SIZE=1MB -sEXIT_RUNTIME=1)
    add_test(NAME pe.unit COMMAND node ${CMAKE_SOURCE_DIR}/tests/wasm/run.mjs $<TARGET_FILE:pe_tests>)
else()
    add_test(NAME pe.unit COMMAND pe_tests)
endif()
