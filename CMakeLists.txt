cmake_minimum_required(VERSION 3.20)

project(NebulaCompiler LANGUAGES CXX)

add_compile_options(-g)

set(CMAKE_CXX_STANDARD 20)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(ENABLE_CLANG_TIDY "Run clang-tidy during compilation" ON)

if(ENABLE_CLANG_TIDY)
    find_program(CLANG_TIDY_EXE NAMES "clang-tidy")
    if(CLANG_TIDY_EXE)
        set(CMAKE_CXX_CLANG_TIDY "${CLANG_TIDY_EXE};--config-file=${CMAKE_SOURCE_DIR}/.clang-tidy")
    else()
        message(WARNING "clang-tidy requested but executable was not found.")
    endif()
endif()

add_subdirectory(src)

target_include_directories(nbu_frontend PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include/frontend
)

target_include_directories(nbu_ir PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include/ir
)
target_include_directories(nbu_backend PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include/backend
)
target_include_directories(argument_parser PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include/compiler
)
enable_testing()
add_subdirectory(tests)