add_library(nbu_ir STATIC
    ir/ir.cpp
    irTranslator/irTranslator.cpp
)

target_link_libraries(nbu_ir PRIVATE nbu_frontend)