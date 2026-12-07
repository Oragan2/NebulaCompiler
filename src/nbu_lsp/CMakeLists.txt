add_library(nbu_lsp_lib STATIC
    json.cpp
    nebula_index.cpp
    lsp_server.cpp
)

target_link_libraries(nbu_lsp_lib PUBLIC nbu_frontend)
target_include_directories(nbu_lsp_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_executable(nbu-lsp lsp_main.cpp)
target_link_libraries(nbu-lsp PRIVATE nbu_lsp_lib)
