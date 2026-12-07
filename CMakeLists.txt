cmake_minimum_required(VERSION 3.20)

project(NebulaCompiler LANGUAGES CXX)

add_compile_options(-g)

set(CMAKE_CXX_STANDARD 20)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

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