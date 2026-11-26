find_package(GTest REQUIRED)
include(GoogleTest)

function(add_nbu_test target_name source_file)
    add_executable(${target_name} ${source_file})
    target_link_libraries(${target_name} PRIVATE
        nbu_ir
        nbu_frontend
        GTest::gtest
        GTest::gtest_main
    )
    gtest_discover_tests(${target_name})
endfunction()

add_nbu_test(lexer_tests lexer_tests.cpp)
add_nbu_test(parser_tests parser_tests.cpp)
add_nbu_test(semantic_tests semantic_tests.cpp)
add_nbu_test(ir_tests ir_tests.cpp)
