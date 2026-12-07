find_package(GTest REQUIRED)
include(GoogleTest)

function(add_nbu_test target_name source_file)
    add_executable(${target_name} ${source_file})
    target_link_libraries(${target_name} PRIVATE
        nbu_ir
        nbu_frontend
        nbu_lsp_lib
        GTest::gtest
        GTest::gtest_main
    )
    gtest_discover_tests(${target_name})
endfunction()

add_nbu_test(lexer_tests lexer_tests.cpp)
add_nbu_test(parser_tests parser_tests.cpp)
add_nbu_test(semantic_tests semantic_tests.cpp)
add_nbu_test(ir_tests ir_tests.cpp)
add_nbu_test(lsp_tests lsp_tests.cpp)

find_package(Python3 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(
        NAME NbuBenchmarkCompileSpeed
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/benchmark_compile_speed.py
                --compiler $<TARGET_FILE:nbu> --lines 2000 --runs 3
    )
    set_tests_properties(NbuBenchmarkCompileSpeed PROPERTIES LABELS benchmark TIMEOUT 60)
endif()
