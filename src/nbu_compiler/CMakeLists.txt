add_subdirectory(argument_parser)

add_executable(nbu main.cpp)

target_link_libraries(nbu PRIVATE nbu_frontend)
target_link_libraries(nbu PRIVATE nbu_ir)
target_link_libraries(nbu PRIVATE nbu_backend)
target_link_libraries(nbu PRIVATE argument_parser)